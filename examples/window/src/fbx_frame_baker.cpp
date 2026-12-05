#include "pch.h"
#include "fbx_frame_baker.h"
#include "third_party/ufbx/ufbx.h"

namespace {
	struct Vec3 {
		double x{}, y{}, z{};
	};

	struct Triangle {
		std::array<Vec3, 3> p;
		uint32_t colorSeed{};
	};

	struct ScreenVertex {
		float x{}, y{}, depth{};
	};

	struct Bounds2 {
		float minX{ std::numeric_limits<float>::max() };
		float minY{ std::numeric_limits<float>::max() };
		float maxX{ std::numeric_limits<float>::lowest() };
		float maxY{ std::numeric_limits<float>::lowest() };
	};

	constexpr std::array<std::array<uint8_t, 3>, 6> baseColors{{
		{{ 95, 188, 255 }}, {{ 255, 145, 104 }}, {{ 147, 226, 151 }},
		{{ 213, 157, 255 }}, {{ 255, 211, 112 }}, {{ 108, 226, 211 }}
	}};

	std::string FormatUfbxError(ufbx_error const& error) {
		char message[1024]{};
		ufbx_format_error(message, sizeof(message), &error);
		return message;
	}

	Vec3 ToVec3(ufbx_vec3 v) { return { v.x, v.y, v.z }; }

	Vec3 Sub(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vec3 Cross(Vec3 a, Vec3 b) {
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}
	double Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	double Length(Vec3 v) { return std::sqrt(Dot(v, v)); }

	Vec3 Project(Vec3 p) {
		// Isometric-ish projection keeps the three FBX axes visible in a sprite.
		return { p.x + p.z * 0.48, p.y + p.z * 0.34, p.x * 0.31 + p.y * 0.54 + p.z * 0.78 };
	}

	void AppendSceneTriangles(ufbx_scene const& scene, std::vector<Triangle>& out) {
		for (size_t ni = 0; ni < scene.nodes.count; ++ni) {
			auto node = scene.nodes.data[ni];
			auto mesh = node->mesh;
			if (!mesh || !mesh->vertex_position.exists || mesh->faces.count == 0) continue;
			auto const& positionAttribute = mesh->skinned_position.exists ? mesh->skinned_position : mesh->vertex_position;

			auto getPosition = [&](size_t cornerIndex) {
				auto p = ufbx_get_vertex_vec3(&positionAttribute, cornerIndex);
				if (mesh->skinned_position.exists && !mesh->skinned_is_local) return ToVec3(p);
				return ToVec3(ufbx_transform_position(&node->geometry_to_world, p));
			};

			for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
				auto face = mesh->faces.data[fi];
				if (face.num_indices < 3) continue;
				std::vector<uint32_t> triangleIndices((face.num_indices - 2) * 3);
				auto triangleCount = ufbx_triangulate_face(triangleIndices.data(), triangleIndices.size(), mesh, face);
				for (size_t t = 0; t < triangleCount; ++t) {
					Triangle tri{};
					tri.p = {
						getPosition(triangleIndices[t * 3]),
						getPosition(triangleIndices[t * 3 + 1]),
						getPosition(triangleIndices[t * 3 + 2])
					};
					tri.colorSeed = static_cast<uint32_t>(ni + fi);
					out.emplace_back(tri);
				}
			}
		}
	}

	float Edge(ScreenVertex const& a, ScreenVertex const& b, float x, float y) {
		return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
	}

	std::array<uint8_t, 4> Shade(Triangle const& tri) {
		auto n = Cross(Sub(tri.p[1], tri.p[0]), Sub(tri.p[2], tri.p[0]));
		auto length = Length(n);
		double light = 0.28;
		if (length > 1e-12) {
			n = { n.x / length, n.y / length, n.z / length };
			constexpr Vec3 lightDir{ -0.35, 0.5, 0.79 };
			light += 0.72 * std::abs(Dot(n, lightDir));
		}
		auto const& base = baseColors[tri.colorSeed % baseColors.size()];
		return {
			static_cast<uint8_t>(std::min(255.0, base[0] * light)),
			static_cast<uint8_t>(std::min(255.0, base[1] * light)),
			static_cast<uint8_t>(std::min(255.0, base[2] * light)), 255
		};
	}

	std::vector<uint8_t> Rasterize(std::vector<Triangle> const& triangles, Bounds2 const& bounds, int32_t width, int32_t height) {
		std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4, 0);
		std::vector<float> depth(static_cast<size_t>(width) * height, std::numeric_limits<float>::lowest());
		auto extentX = std::max(1e-5f, bounds.maxX - bounds.minX);
		auto extentY = std::max(1e-5f, bounds.maxY - bounds.minY);
		auto scale = std::min(width * 0.78f / extentX, height * 0.78f / extentY);
		auto centerX = (bounds.minX + bounds.maxX) * 0.5f;
		auto centerY = (bounds.minY + bounds.maxY) * 0.5f;
		auto project = [&](Vec3 p) {
			auto q = Project(p);
			return ScreenVertex{
				width * 0.5f + (static_cast<float>(q.x) - centerX) * scale,
				height * 0.5f - (static_cast<float>(q.y) - centerY) * scale,
				static_cast<float>(q.z)
			};
		};

		for (auto const& tri : triangles) {
			std::array<ScreenVertex, 3> v{ project(tri.p[0]), project(tri.p[1]), project(tri.p[2]) };
			auto area = Edge(v[0], v[1], v[2].x, v[2].y);
			if (std::abs(area) < 1e-5f) continue;
			auto minX = std::clamp(static_cast<int32_t>(std::floor(std::min({ v[0].x, v[1].x, v[2].x }))), 0, width - 1);
			auto maxX = std::clamp(static_cast<int32_t>(std::ceil(std::max({ v[0].x, v[1].x, v[2].x }))), 0, width - 1);
			auto minY = std::clamp(static_cast<int32_t>(std::floor(std::min({ v[0].y, v[1].y, v[2].y }))), 0, height - 1);
			auto maxY = std::clamp(static_cast<int32_t>(std::ceil(std::max({ v[0].y, v[1].y, v[2].y }))), 0, height - 1);
			auto color = Shade(tri);
			for (int32_t y = minY; y <= maxY; ++y) for (int32_t x = minX; x <= maxX; ++x) {
				auto px = x + 0.5f, py = y + 0.5f;
				auto w0 = Edge(v[1], v[2], px, py) / area;
				auto w1 = Edge(v[2], v[0], px, py) / area;
				auto w2 = 1.f - w0 - w1;
				if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
				auto z = w0 * v[0].depth + w1 * v[1].depth + w2 * v[2].depth;
				auto idx = static_cast<size_t>(y) * width + x;
				if (z <= depth[idx]) continue;
				depth[idx] = z;
				std::memcpy(rgba.data() + idx * 4, color.data(), color.size());
			}
		}
		return rgba;
	}
}

std::vector<xx::Frame> FbxFrameBaker::Bake(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	uint32_t framesPerSecond,
	int32_t width,
	int32_t height) {
	if (framesPerSecond == 0 || framesPerSecond > 120) throw std::invalid_argument("FBX bake FPS must be between 1 and 120");
	if (width < 8 || height < 8 || width > 512 || height > 512) throw std::invalid_argument("FBX frame size must be between 8 and 512 pixels");

	ufbx_error error{};
	ufbx_load_opts loadOpts{};
	loadOpts.generate_missing_normals = true;
	auto nativePath = fbxPath.string();
	std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> source(
		ufbx_load_file(nativePath.c_str(), &loadOpts, &error), ufbx_free_scene);
	if (!source) throw std::runtime_error(std::format("Could not load FBX '{}': {}", nativePath, FormatUfbxError(error)));

	std::string animationNameCopy(animationName);
	auto stack = ufbx_find_anim_stack(source.get(), animationNameCopy.c_str());
	if (!stack) {
		std::string available;
		for (size_t i = 0; i < source->anim_stacks.count; ++i) {
			if (!available.empty()) available += ", ";
			auto const& name = source->anim_stacks.data[i]->name;
			available.append(name.data, name.length);
		}
		throw std::runtime_error(std::format("Animation '{}' not found in '{}'. Available: {}", animationNameCopy, nativePath, available.empty() ? "(none)" : available));
	}
	auto duration = stack->time_end - stack->time_begin;
	if (!(duration > 0.0) || !std::isfinite(duration)) throw std::runtime_error(std::format("Animation '{}' in '{}' has no duration", animationNameCopy, nativePath));
	auto frameCount = std::clamp(static_cast<int32_t>(std::ceil(duration * framesPerSecond)), 1, 600);

	std::vector<std::vector<Triangle>> framesData;
	framesData.reserve(frameCount);
	Bounds2 bounds;
	ufbx_evaluate_opts evalOpts{};
	evalOpts.evaluate_skinning = true;
	for (int32_t i = 0; i < frameCount; ++i) {
		ufbx_error evalError{};
		auto sampleTime = stack->time_begin + std::min<double>(i / static_cast<double>(framesPerSecond), duration);
		std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> evaluated(
			ufbx_evaluate_scene(source.get(), stack->anim, sampleTime, &evalOpts, &evalError), ufbx_free_scene);
		if (!evaluated) throw std::runtime_error(std::format("Could not evaluate '{}': {}", animationNameCopy, FormatUfbxError(evalError)));
		framesData.emplace_back();
		AppendSceneTriangles(*evaluated, framesData.back());
		for (auto const& tri : framesData.back()) for (auto p : tri.p) {
			auto q = Project(p);
			bounds.minX = std::min(bounds.minX, static_cast<float>(q.x));
			bounds.minY = std::min(bounds.minY, static_cast<float>(q.y));
			bounds.maxX = std::max(bounds.maxX, static_cast<float>(q.x));
			bounds.maxY = std::max(bounds.maxY, static_cast<float>(q.y));
		}
	}
	if (bounds.minX == std::numeric_limits<float>::max()) throw std::runtime_error(std::format("FBX '{}' contains no renderable triangles", nativePath));

	std::vector<xx::Frame> frames;
	frames.reserve(frameCount);
	for (auto const& triangles : framesData) {
		auto pixels = Rasterize(triangles, bounds, width, height);
		auto texture = xx::MakeShared<xx::GLTexture>(xx::LoadGLTexture(pixels.data(), width, height, xx::GL_RGBA));
		texture->SetParm(xx::GL_LINEAR, xx::GL_CLAMP_TO_EDGE);
		frames.emplace_back(std::move(texture));
	}
	return frames;
}
