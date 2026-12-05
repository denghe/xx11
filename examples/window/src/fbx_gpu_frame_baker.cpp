#include "pch.h"
#include "fbx_gpu_frame_baker.h"
#include "third_party/ufbx/ufbx.h"
#include <xx_framebuffer.h>
#include <fstream>
#include <map>
#include <numbers>
#include <unordered_map>

namespace {
	using Vec3 = FbxGpuFrameBaker::Vec3;
	// Interactive previews rebake on mouse input; synchronous tracing stalls them.
	constexpr bool EnableBakerLog = false;

	void BakerLog(std::string_view message) noexcept {
		if constexpr (!EnableBakerLog) return;
		try {
			static std::mutex mutex;
			std::lock_guard lock(mutex);
			auto path = std::filesystem::current_path() / "fbx_gpu_baker.log";
			std::ofstream output(path, std::ios::binary | std::ios::app);
			if (output) {
				output.write(message.data(), static_cast<std::streamsize>(message.size()));
				output.put('\n');
				output.flush();
			}
#if defined(_WIN32)
			std::string debugMessage(message);
			debugMessage.push_back('\n');
			OutputDebugStringA(debugMessage.c_str());
#endif
			std::fwrite(message.data(), 1, message.size(), stderr);
			std::fwrite("\n", 1, 1, stderr);
			std::fflush(stderr);
		}
		catch (...) {
		}
	}

	struct Vertex {
		float px, py, pz;
		float nx, ny, nz;
		float r, g, b, a;
		float uv[7][2];
	};
	static_assert(sizeof(Vertex) == 96);

	struct Matrix4 {
		float m[4][4]{};
	};

	struct CameraConstants {
		Matrix4 viewProjection;
		float cameraPosition[4];
		float lightDirection[4];
		float ambient[4];
		float diffuse[4];
		float specular[4];
		float renderSettings[4];
		float pointLightPositionRange[4][4];
		float pointLightColorIntensity[4][4];
		float pointLightCount[4];
	};
	static_assert(sizeof(CameraConstants) % 16 == 0);

	struct MaterialConstants {
		float baseColor[4];
		float surface[4];             // roughness, metalness, opacity, normal scale
		float specular[4];            // RGB specular tint, A specular multiplier
		float emissive[4];
		float maps0[4];               // base color, roughness, metalness, normal
		float maps1[4];               // emissive, opacity, alpha clip, alpha cutoff
		float maps2[4];               // specular
	};
	static_assert(sizeof(MaterialConstants) % 16 == 0);

	struct Bounds3 {
		Vec3 min{ FLT_MAX, FLT_MAX, FLT_MAX };
		Vec3 max{ -FLT_MAX, -FLT_MAX, -FLT_MAX };
	};

	struct GpuTexture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> linearView;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srgbView;
		Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
		bool hasTransparentPixels{};
	};

	struct TextureSlot {
		std::shared_ptr<GpuTexture> gpu;
		std::string uvSet;
		ufbx_matrix uvToTexture{};
		bool enabled{};
		bool srgb{};
	};

	struct SurfaceMaterial {
		std::array<float, 4> baseColor{ 1.f, 1.f, 1.f, 1.f };
		std::array<float, 4> specular{ 1.f, 1.f, 1.f, 1.f };
		std::array<float, 4> emissive{ 0.f, 0.f, 0.f, 1.f };
		float roughness{ 0.68f };
		float metalness{};
		float opacity{ 1.f };
		std::array<TextureSlot, 7> maps;
	};

	struct DrawBatch {
		size_t nodeIndex{};
		uint32_t materialIndex{};
		uint32_t startIndex{};
		uint32_t indexCount{};
		SurfaceMaterial surface;
		bool hasTransparentPixels{};
	};

	using MaterialKey = std::pair<size_t, uint32_t>;

	struct GpuTargets {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> color;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> depth;
		Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv;
	};

	class D3DStateRestore {
		ID3D11DeviceContext* context{};
		Microsoft::WRL::ComPtr<ID3D11BlendState> blend;
		Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depth;
		Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer;
		std::array<ID3D11ShaderResourceView*, 7> shaderResources{};
		std::array<ID3D11SamplerState*, 7> samplers{};
		FLOAT blendFactor[4]{};
		UINT sampleMask{}, stencilRef{};
	public:
		explicit D3DStateRestore(ID3D11DeviceContext* c) : context(c) {
			if (!context) return;
			context->OMGetBlendState(&blend, blendFactor, &sampleMask);
			context->OMGetDepthStencilState(&depth, &stencilRef);
			context->RSGetState(&rasterizer);
			context->PSGetShaderResources(0, static_cast<UINT>(shaderResources.size()), shaderResources.data());
			context->PSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
		}
		~D3DStateRestore() {
			if (!context) return;
			context->OMSetBlendState(blend.Get(), blendFactor, sampleMask);
			context->OMSetDepthStencilState(depth.Get(), stencilRef);
			context->RSSetState(rasterizer.Get());
			context->PSSetShaderResources(0, static_cast<UINT>(shaderResources.size()), shaderResources.data());
			context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
			for (auto* resource : shaderResources) if (resource) resource->Release();
			for (auto* sampler : samplers) if (sampler) sampler->Release();
		}
	};

	constexpr std::string_view vertexShader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProjection;
    float4 cameraPosition;
    float4 lightDirection;
    float4 ambient;
    float4 diffuse;
    float4 specular;
    float4 renderSettings;
    float4 pointLightPositionRange[4];
    float4 pointLightColorIntensity[4];
    float4 pointLightCount;
};
struct I {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 color : COLOR;
    float2 uv0 : TEXCOORD0;
#if !FBX_SINGLE_BASE_COLOR
    float2 uv1 : TEXCOORD1; float2 uv2 : TEXCOORD2;
    float2 uv3 : TEXCOORD3; float2 uv4 : TEXCOORD4; float2 uv5 : TEXCOORD5; float2 uv6 : TEXCOORD6;
#endif
};
struct O {
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD7;
    float3 normal : NORMAL;
    float4 color : COLOR;
    float2 uv0 : TEXCOORD0;
#if !FBX_SINGLE_BASE_COLOR
    float2 uv1 : TEXCOORD1; float2 uv2 : TEXCOORD2;
    float2 uv3 : TEXCOORD3; float2 uv4 : TEXCOORD4; float2 uv5 : TEXCOORD5; float2 uv6 : TEXCOORD6;
#endif
};
O main(I i) {
    O o;
    o.position = mul(float4(i.position, 1.0), viewProjection);
    o.worldPosition = i.position;
    o.normal = i.normal;
    o.color = i.color;
    o.uv0 = i.uv0;
#if !FBX_SINGLE_BASE_COLOR
    o.uv1 = i.uv1; o.uv2 = i.uv2; o.uv3 = i.uv3;
    o.uv4 = i.uv4; o.uv5 = i.uv5; o.uv6 = i.uv6;
#endif
    return o;
})";

	constexpr std::string_view pixelShader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProjection;
    float4 cameraPosition;
    float4 lightDirection;
    float4 ambient;
    float4 diffuse;
    float4 specular;
    float4 renderSettings;
    float4 pointLightPositionRange[4];
    float4 pointLightColorIntensity[4];
    float4 pointLightCount;
};
cbuffer Surface : register(b1) {
    float4 baseColor;
    float4 surface;
    float4 materialSpecular;
    float4 emissive;
    float4 maps0;
    float4 maps1;
    float4 maps2;
};
Texture2D baseColorMap : register(t0);
SamplerState baseSampler : register(s0);
#if !FBX_SINGLE_BASE_COLOR
Texture2D roughnessMap : register(t1);
Texture2D metalnessMap : register(t2);
Texture2D normalMap : register(t3);
Texture2D emissiveMap : register(t4);
Texture2D opacityMap : register(t5);
Texture2D specularMap : register(t6);
SamplerState roughnessSampler : register(s1);
SamplerState metalnessSampler : register(s2);
SamplerState normalSampler : register(s3);
SamplerState emissiveSampler : register(s4);
SamplerState opacitySampler : register(s5);
SamplerState specularSampler : register(s6);
#endif
struct I {
    float4 position : SV_POSITION; float3 worldPosition : TEXCOORD7; float3 normal : NORMAL; float4 color : COLOR;
    float2 uv0 : TEXCOORD0;
#if !FBX_SINGLE_BASE_COLOR
    float2 uv1 : TEXCOORD1; float2 uv2 : TEXCOORD2;
    float2 uv3 : TEXCOORD3; float2 uv4 : TEXCOORD4; float2 uv5 : TEXCOORD5; float2 uv6 : TEXCOORD6;
#endif
};
float3 FresnelSchlick(float cosine, float3 f0) { return f0 + (1.0 - f0) * pow(1.0 - saturate(cosine), 5.0); }
float DistributionGGX(float ndoth, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = ndoth * ndoth * (a2 - 1.0) + 1.0;
    return a2 / max(3.14159265 * d * d, 0.0001);
}
float GeometrySchlick(float ndotv, float roughness) {
    float k = (roughness + 1.0); k = k * k / 8.0;
    return ndotv / max(ndotv * (1.0 - k) + k, 0.0001);
}
float3 LinearToSRGB(float3 value) {
    value = max(value, 0.0);
    float3 low = value * 12.92;
    float3 high = 1.055 * pow(value, 1.0 / 2.4) - 0.055;
    return lerp(low, high, step(0.0031308, value));
}
float3 ShadeLight(float3 n, float3 v, float3 albedo, float roughness, float metalness,
                  float3 specTint, float specularScale, float3 lightDir, float3 radiance) {
    float ndotl = saturate(dot(n, lightDir));
    if (ndotl <= 0.0) return 0.0;
    float3 h = normalize(v + lightDir);
    float ndotv = max(saturate(dot(n, v)), 0.001);
    float ndoth = saturate(dot(n, h));
    float hdotv = saturate(dot(h, v));
    float3 f0 = lerp(0.04 * specTint, albedo, metalness);
    float3 f = FresnelSchlick(hdotv, f0);
    float d = DistributionGGX(ndoth, roughness);
    float g = GeometrySchlick(ndotv, roughness) * GeometrySchlick(ndotl, roughness);
    float3 spec = d * g * f / max(4.0 * ndotv * ndotl, 0.001);
    float3 kd = (1.0 - f) * (1.0 - metalness);
    return (kd * albedo / 3.14159265 + spec * specularScale) * radiance * ndotl;
}
float4 main(I i) : SV_TARGET {
#if FBX_SINGLE_BASE_COLOR
    float4 texel = baseColorMap.Sample(baseSampler, i.uv0);
#else
    float4 texel = maps0.x > 0.5 ? baseColorMap.Sample(baseSampler, i.uv0) : 1.0;
#endif
    float3 albedo = max(0.0, i.color.rgb * baseColor.rgb * texel.rgb);
    float alpha = saturate(i.color.a * baseColor.a * texel.a * surface.z);
#if !FBX_SINGLE_BASE_COLOR
    if (maps1.y > 0.5) alpha *= opacityMap.Sample(opacitySampler, i.uv5).r;
#endif
    if (maps1.z > 0.5) clip(alpha - maps1.w);

    float roughness = surface.x;
#if !FBX_SINGLE_BASE_COLOR
    if (maps0.y > 0.5) roughness *= roughnessMap.Sample(roughnessSampler, i.uv1).r;
#endif
    roughness = clamp(roughness, 0.04, 1.0);
    float metalness = surface.y;
#if !FBX_SINGLE_BASE_COLOR
    if (maps0.z > 0.5) metalness *= metalnessMap.Sample(metalnessSampler, i.uv2).r;
#endif
    metalness = saturate(metalness);
    float3 specTint = materialSpecular.rgb * materialSpecular.a * specular.rgb;
#if !FBX_SINGLE_BASE_COLOR
    if (maps2.x > 0.5) specTint *= specularMap.Sample(specularSampler, i.uv6).rgb;
#endif

    float3 n = normalize(i.normal);
#if !FBX_SINGLE_BASE_COLOR
    if (maps0.w > 0.5) {
        float3 mapN = normalMap.Sample(normalSampler, i.uv3).xyz * 2.0 - 1.0;
        mapN.xy *= surface.w;
        float3 dp1 = ddx(i.worldPosition), dp2 = ddy(i.worldPosition);
        float2 duv1 = ddx(i.uv3), duv2 = ddy(i.uv3);
        float det = duv1.x * duv2.y - duv1.y * duv2.x;
        if (abs(det) > 0.00001) {
            float3 t = normalize((dp1 * duv2.y - dp2 * duv1.y) / det);
            float3 b = normalize((-dp1 * duv2.x + dp2 * duv1.x) / det);
            n = normalize(t * mapN.x + b * mapN.y + n * mapN.z);
        }
    }
#endif
    float3 v = normalize(cameraPosition.xyz - i.worldPosition);
    float3 color = ambient.rgb * albedo * (1.0 - metalness);
    if (renderSettings.x > 0.5) {
        color += ShadeLight(n, v, albedo, roughness, metalness, specTint,
            specular.a, normalize(lightDirection.xyz), diffuse.rgb);
        [unroll] for (int lightIndex = 0; lightIndex < 4; ++lightIndex) {
            if (lightIndex >= (int)pointLightCount.x) break;
            float3 toLight = pointLightPositionRange[lightIndex].xyz - i.worldPosition;
            float distanceToLight = length(toLight);
            float range = pointLightPositionRange[lightIndex].w;
            float attenuation = saturate(1.0 - distanceToLight / max(range, 0.001));
            attenuation *= attenuation;
            color += ShadeLight(n, v, albedo, roughness, metalness, specTint,
                specular.a,
                toLight / max(distanceToLight, 0.001),
                pointLightColorIntensity[lightIndex].rgb * pointLightColorIntensity[lightIndex].a * attenuation);
        }
    }
    float3 glow = emissive.rgb;
#if !FBX_SINGLE_BASE_COLOR
    if (maps1.x > 0.5) glow *= emissiveMap.Sample(emissiveSampler, i.uv4).rgb;
#endif
    color += glow;
    color = max(0.0, color * renderSettings.y);
    if (renderSettings.z > 0.5) color = color / (1.0 + color);
    // Baked frames are regular UNORM textures later sampled by the sprite
    // renderer, so encode the linear lighting result for display.
    return float4(saturate(LinearToSRGB(color)), alpha);
})";

	void InitMaterialPipeline(xx::DX11Pipeline& pipeline, bool singleBaseColor) {
		// Both variants share the lighting, alpha and output formulas above.
		// Preprocessing removes the unused UVs, textures and material-map code.
		auto defines = singleBaseColor ? "#define FBX_SINGLE_BASE_COLOR 1\n" : "#define FBX_SINGLE_BASE_COLOR 0\n";
		auto vs = defines + std::string(vertexShader);
		auto ps = defines + std::string(pixelShader);
		if (singleBaseColor) {
			pipeline.Init(vs, ps, {
				{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, px), false, 0},
				{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, nx), false, 0},
				{"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, r), false, 0},
				{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv), false, 0}
			}, sizeof(Vertex));
		} else {
			pipeline.Init(vs, ps, {
				{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, px), false, 0},
				{"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, nx), false, 0},
				{"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, r), false, 0},
				{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv), false, 0},
				{"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 2, false, 0},
				{"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 4, false, 0},
				{"TEXCOORD", 3, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 6, false, 0},
				{"TEXCOORD", 4, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 8, false, 0},
				{"TEXCOORD", 5, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 10, false, 0},
				{"TEXCOORD", 6, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv) + sizeof(float) * 12, false, 0}
			}, sizeof(Vertex));
		}
	}

	Vec3 Add(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vec3 Sub(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vec3 Mul(Vec3 a, float b) { return { a.x * b, a.y * b, a.z * b }; }
	Vec3 Hadamard(Vec3 a, Vec3 b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
	Vec3 RotateEulerDegrees(Vec3 p, Vec3 degrees) {
		// Apply intrinsic XYZ Euler rotation.  Keeping this in the baker (rather
		// than in the camera) makes the transform affect bounds, normals and
		// auto-framing consistently.
		auto const d = std::numbers::pi_v<float> / 180.f;
		auto sx = std::sin(degrees.x * d), cx = std::cos(degrees.x * d);
		auto sy = std::sin(degrees.y * d), cy = std::cos(degrees.y * d);
		auto sz = std::sin(degrees.z * d), cz = std::cos(degrees.z * d);
		Vec3 x{ p.x, cx * p.y - sx * p.z, sx * p.y + cx * p.z };
		Vec3 y{ cy * x.x + sy * x.z, x.y, -sy * x.x + cy * x.z };
		return { cz * y.x - sz * y.y, sz * y.x + cz * y.y, y.z };
	}
	float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	Vec3 Cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	float Length(Vec3 v) { return std::sqrt(Dot(v, v)); }
	Vec3 Normalize(Vec3 v, char const* what) {
		auto len = Length(v);
		if (!(len > 1e-8f) || !std::isfinite(len)) throw std::invalid_argument(std::format("Invalid {} vector", what));
		return Mul(v, 1.f / len);
	}
	Vec3 ToVec3(ufbx_vec3 v) { return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) }; }
	Vec3 TransformPosition(ufbx_matrix const& m, ufbx_vec3 p) { return ToVec3(ufbx_transform_position(&m, p)); }
	Vec3 TransformNormal(ufbx_matrix const& m, ufbx_vec3 normal) {
		// Inverse-transpose of the affine 3x3 linear part, robust under nonuniform scale.
		Vec3 x{ static_cast<float>(m.cols[0].x), static_cast<float>(m.cols[0].y), static_cast<float>(m.cols[0].z) };
		Vec3 y{ static_cast<float>(m.cols[1].x), static_cast<float>(m.cols[1].y), static_cast<float>(m.cols[1].z) };
		Vec3 z{ static_cast<float>(m.cols[2].x), static_cast<float>(m.cols[2].y), static_cast<float>(m.cols[2].z) };
		auto c0 = Cross(y, z), c1 = Cross(z, x), c2 = Cross(x, y);
		auto determinant = Dot(x, c0);
		if (std::abs(determinant) < 1e-10f) return Normalize(ToVec3(ufbx_transform_direction(&m, normal)), "normal");
		auto n = ToVec3(normal);
		return Normalize(Mul(Add(Add(Mul(c0, n.x), Mul(c1, n.y)), Mul(c2, n.z)), 1.f / determinant), "normal");
	}

	Matrix4 Multiply(Matrix4 const& a, Matrix4 const& b) {
		Matrix4 c{};
		for (int r = 0; r < 4; ++r) for (int col = 0; col < 4; ++col)
			for (int k = 0; k < 4; ++k) c.m[r][col] += a.m[r][k] * b.m[k][col];
		return c;
	}
	Matrix4 LookAtRH(Vec3 eye, Vec3 target, Vec3 up) {
		auto z = Normalize(Sub(eye, target), "camera forward");
		auto x = Normalize(Cross(up, z), "camera up/forward cross");
		auto y = Cross(z, x);
		Matrix4 m{};
		m.m[0][0] = x.x; m.m[0][1] = y.x; m.m[0][2] = z.x;
		m.m[1][0] = x.y; m.m[1][1] = y.y; m.m[1][2] = z.y;
		m.m[2][0] = x.z; m.m[2][1] = y.z; m.m[2][2] = z.z;
		m.m[3][0] = -Dot(x, eye); m.m[3][1] = -Dot(y, eye); m.m[3][2] = -Dot(z, eye); m.m[3][3] = 1.f;
		return m;
	}
	Matrix4 PerspectiveFovRH(float fovYRadians, float aspect, float nearPlane, float farPlane) {
		auto y = 1.f / std::tan(fovYRadians * 0.5f);
		auto x = y / aspect;
		Matrix4 m{};
		m.m[0][0] = x;
		m.m[1][1] = y;
		m.m[2][2] = farPlane / (nearPlane - farPlane);
		m.m[2][3] = -1.f;
		m.m[3][2] = nearPlane * farPlane / (nearPlane - farPlane);
		return m;
	}

	std::string FormatUfbxError(ufbx_error const& error) {
		char message[1024]{};
		ufbx_format_error(message, sizeof(message), &error);
		return message;
	}

	std::string UfbxString(ufbx_string value) {
		return value.data ? std::string(value.data, value.length) : std::string{};
	}

	ufbx_texture const* GetFileTexture(ufbx_texture const* texture) {
		if (!texture) return nullptr;
		if (texture->type == UFBX_TEXTURE_FILE) return texture;
		// Layered/shader graphs need a material-specific compositor. A single
		// underlying file is still useful for common exporter wrapper nodes.
		if (texture->file_textures.count == 1) return texture->file_textures.data[0];
		return nullptr;
	}

	std::vector<uint8_t> ReadTextureBytes(ufbx_texture const& texture, std::filesystem::path const& fbxPath) {
		if (texture.content.data && texture.content.size) {
			auto data = static_cast<uint8_t const*>(texture.content.data);
			return { data, data + texture.content.size };
		}

		std::vector<std::filesystem::path> candidates;
		auto addPath = [&](ufbx_string name) {
			if (!name.data || !name.length) return;
			auto path = std::filesystem::u8path(name.data, name.data + name.length);
			if (path.is_absolute()) candidates.emplace_back(std::move(path));
			else {
				candidates.emplace_back(fbxPath.parent_path() / path);
				candidates.emplace_back(std::move(path));
			}
		};
		addPath(texture.filename);
		addPath(texture.relative_filename);
		addPath(texture.absolute_filename);
		// FBX files commonly retain an authoring machine's absolute texture path.
		// When that machine-specific path is stale, exporters often ship the image
		// beside the FBX (as mage.fbx does), so try the original basename locally.
		auto addLocalBasename = [&](ufbx_string name) {
			if (!name.data || !name.length) return;
			auto sourcePath = std::filesystem::u8path(name.data, name.data + name.length);
			auto basename = sourcePath.filename();
			if (!basename.empty()) candidates.emplace_back(fbxPath.parent_path() / basename);
		};
		addLocalBasename(texture.filename);
		addLocalBasename(texture.relative_filename);
		for (auto const& path : candidates) {
			std::error_code ec;
			auto size = std::filesystem::file_size(path, ec);
			if (ec || size == 0 || size > 128ull * 1024 * 1024 || size > INT_MAX) continue;
			std::ifstream file(path, std::ios::binary);
			if (!file) continue;
			std::vector<uint8_t> bytes(static_cast<size_t>(size));
			file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			if (file) return bytes;
		}
		throw std::runtime_error(std::format("Could not read FBX texture '{}' (embedded content is absent)", UfbxString(texture.filename)));
	}

	std::shared_ptr<GpuTexture> CreateGpuTexture(ufbx_texture const& texture,
		std::filesystem::path const& fbxPath, FbxGpuFrameBaker::Options const& options) {
		BakerLog(std::format("texture: loading '{}'", UfbxString(texture.filename)));
		auto bytes = ReadTextureBytes(texture, fbxPath);
		xx::STBImage image(bytes.data(), bytes.size());
		if (!image.buf || image.w <= 0 || image.h <= 0 || image.w > 16384 || image.h > 16384)
			throw std::runtime_error(std::format("Could not decode FBX texture '{}'", UfbxString(texture.filename)));
		auto pixelsCount = static_cast<size_t>(image.w) * static_cast<size_t>(image.h);
		if (pixelsCount > 128ull * 1024 * 1024 / 4) throw std::runtime_error("FBX texture exceeds the 128 MiB decoded image limit");
		std::vector<uint8_t> rgba(pixelsCount * 4);
		for (size_t i = 0; i < pixelsCount; ++i) {
			auto src = static_cast<size_t>(image.comp) * i;
			auto dst = i * 4;
			switch (image.comp) {
			case 1: rgba[dst] = rgba[dst + 1] = rgba[dst + 2] = image.buf[src]; rgba[dst + 3] = 255; break;
			case 2: rgba[dst] = rgba[dst + 1] = rgba[dst + 2] = image.buf[src]; rgba[dst + 3] = image.buf[src + 1]; break;
			case 3: rgba[dst] = image.buf[src]; rgba[dst + 1] = image.buf[src + 1]; rgba[dst + 2] = image.buf[src + 2]; rgba[dst + 3] = 255; break;
			case 4: rgba[dst] = image.buf[src]; rgba[dst + 1] = image.buf[src + 1]; rgba[dst + 2] = image.buf[src + 2]; rgba[dst + 3] = image.buf[src + 3]; break;
			default: throw std::runtime_error("FBX texture has an unsupported channel count");
			}
		}

		auto device = xx::DX11GetDevice();
		if (!device) throw std::runtime_error("GPU FBX baking requires an initialized D3D11 device");
		auto result = std::make_shared<GpuTexture>();
		// Alpha channel presence does not mean that the image contains any
		// transparent texels. Treating an opaque RGBA atlas as transparent
		// disables depth writes for the whole material batch and exposes the
		// model's backfaces through its front surfaces.
		result->hasTransparentPixels = false;
		if (image.comp == 2 || image.comp == 4) {
			for (size_t i = 3; i < rgba.size(); i += 4) {
				if (rgba[i] != 255) { result->hasTransparentPixels = true; break; }
			}
		}
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = static_cast<UINT>(image.w); desc.Height = static_cast<UINT>(image.h);
		desc.MipLevels = 1; desc.ArraySize = 1; desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
		desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA initial{};
		initial.pSysMem = rgba.data(); initial.SysMemPitch = static_cast<UINT>(image.w * 4);
		auto hr = device->CreateTexture2D(&desc, &initial, &result->texture);
		if (FAILED(hr)) throw std::runtime_error("Could not create a D3D11 texture for an FBX material");
		D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; srvDesc.Texture2D.MipLevels = 1;
		srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		hr = device->CreateShaderResourceView(result->texture.Get(), &srvDesc, &result->linearView);
		if (FAILED(hr)) throw std::runtime_error("Could not create a linear D3D11 view for an FBX material texture");
		srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		hr = device->CreateShaderResourceView(result->texture.Get(), &srvDesc, &result->srgbView);
		if (FAILED(hr)) throw std::runtime_error("Could not create an sRGB D3D11 view for an FBX material texture");

		D3D11_SAMPLER_DESC sampler{};
		switch (options.textureFilter) {
		case FbxGpuFrameBaker::TextureFilter::Point: sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; break;
		case FbxGpuFrameBaker::TextureFilter::Linear: sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; break;
		case FbxGpuFrameBaker::TextureFilter::Anisotropic: sampler.Filter = D3D11_FILTER_ANISOTROPIC; break;
		}
		sampler.AddressU = texture.wrap_u == UFBX_WRAP_REPEAT ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.AddressV = texture.wrap_v == UFBX_WRAP_REPEAT ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sampler.MaxAnisotropy = std::clamp(options.maxAnisotropy, 1u, 16u);
		sampler.ComparisonFunc = D3D11_COMPARISON_NEVER; sampler.MinLOD = 0.f; sampler.MaxLOD = D3D11_FLOAT32_MAX;
		hr = device->CreateSamplerState(&sampler, &result->sampler);
		if (FAILED(hr)) throw std::runtime_error("Could not create a D3D11 sampler for an FBX material texture");
		BakerLog(std::format("texture: ready '{}' {}x{} channels={} transparentPixels={}", UfbxString(texture.filename), image.w, image.h, image.comp, result->hasTransparentPixels ? 1 : 0));
		return result;
	}

	using TextureCache = std::unordered_map<ufbx_texture const*, std::shared_ptr<GpuTexture>>;

	TextureSlot MakeTextureSlot(ufbx_material_map const& map, bool srgb,
		std::filesystem::path const& fbxPath, FbxGpuFrameBaker::Options const& options, TextureCache& cache) {
		TextureSlot slot;
		slot.srgb = srgb;
		if (!options.useFbxTextures || !map.texture_enabled || !map.texture) return slot;
		auto fileTexture = GetFileTexture(map.texture);
		if (!fileTexture) return slot;
		auto iter = cache.find(fileTexture);
		if (iter == cache.end()) iter = cache.emplace(fileTexture, CreateGpuTexture(*fileTexture, fbxPath, options)).first;
		slot.gpu = iter->second;
		slot.uvSet = UfbxString(map.texture->uv_set);
		slot.uvToTexture = map.texture->uv_to_texture;
		slot.enabled = true;
		return slot;
	}

	bool MapHasValueOrTexture(ufbx_material_map const& map) {
		return map.has_value || (map.texture_enabled && map.texture);
	}

	ufbx_material_map const& PreferMap(ufbx_material_map const& primary, ufbx_material_map const& fallback) {
		return MapHasValueOrTexture(primary) ? primary : fallback;
	}

	bool HasTransparentVertexColor(ufbx_mesh const& mesh, uint32_t materialIndex) {
		if (!mesh.vertex_color.exists) return false;
		for (size_t fi = 0; fi < mesh.faces.count; ++fi) {
			auto const& face = mesh.faces.data[fi];
			auto faceMaterial = mesh.face_material.count > fi ? mesh.face_material.data[fi] : 0u;
			if (faceMaterial != materialIndex) continue;
			for (size_t corner = face.index_begin; corner < static_cast<size_t>(face.index_begin) + face.num_indices; ++corner) {
				auto color = ufbx_get_vertex_vec4(&mesh.vertex_color, corner);
				if (color.w < 0.999) return true;
			}
		}
		return false;
	}

	void SetColor(std::array<float, 4>& target, ufbx_material_map const& map) {
		if (!map.has_value) return;
		if (map.value_components >= 3) {
			target[0] = static_cast<float>(map.value_vec3.x);
			target[1] = static_cast<float>(map.value_vec3.y);
			target[2] = static_cast<float>(map.value_vec3.z);
			if (map.value_components >= 4) target[3] = static_cast<float>(map.value_vec4.w);
		} else if (map.value_components == 1) {
			target[0] = target[1] = target[2] = static_cast<float>(map.value_real);
		}
	}

	float MapScalar(ufbx_material_map const& map, float fallback) {
		return map.has_value && map.value_components > 0 ? static_cast<float>(map.value_real) : fallback;
	}

	SurfaceMaterial MakeSurfaceMaterial(ufbx_material const* material,
		std::filesystem::path const& fbxPath, FbxGpuFrameBaker::Options const& options, TextureCache& cache) {
		SurfaceMaterial out;
		out.roughness = std::sqrt(2.f / (options.shininess + 2.f));
		if (!material || !options.useFbxMaterials) return out;

		auto const& pbr = material->pbr;
		auto const& fbx = material->fbx;
		auto const& baseColor = PreferMap(pbr.base_color, fbx.diffuse_color);
		SetColor(out.baseColor, baseColor);
		out.baseColor[0] *= MapScalar(pbr.base_factor, MapScalar(fbx.diffuse_factor, 1.f));
		out.baseColor[1] *= MapScalar(pbr.base_factor, MapScalar(fbx.diffuse_factor, 1.f));
		out.baseColor[2] *= MapScalar(pbr.base_factor, MapScalar(fbx.diffuse_factor, 1.f));

		out.roughness = MapScalar(pbr.roughness, out.roughness);
		if (!pbr.roughness.has_value && fbx.specular_exponent.has_value) {
			auto exponent = std::max(0.f, static_cast<float>(fbx.specular_exponent.value_real));
			out.roughness = std::sqrt(2.f / (exponent + 2.f));
		}
		out.metalness = MapScalar(pbr.metalness, 0.f);
		auto const& specular = PreferMap(pbr.specular_color, fbx.specular_color);
		SetColor(out.specular, specular);
		out.specular[3] = MapScalar(pbr.specular_factor, 1.f);
		out.opacity = MapScalar(pbr.opacity, 1.f);
		if (!pbr.opacity.has_value && (fbx.transparency_factor.has_value || fbx.transparency_color.has_value)) {
			// Legacy FBX transparency is color * factor: black stays opaque even at factor 1.
			std::array<float, 4> transparencyColor{ 1.f, 1.f, 1.f, 1.f };
			SetColor(transparencyColor, fbx.transparency_color);
			auto transparency = (transparencyColor[0] + transparencyColor[1] + transparencyColor[2]) / 3.f;
			transparency *= MapScalar(fbx.transparency_factor, 1.f);
			out.opacity = 1.f - std::clamp(transparency, 0.f, 1.f);
		}

		auto const& emission = PreferMap(pbr.emission_color, fbx.emission_color);
		SetColor(out.emissive, emission);
		out.emissive[0] *= MapScalar(pbr.emission_factor, MapScalar(fbx.emission_factor, 1.f));
		out.emissive[1] *= MapScalar(pbr.emission_factor, MapScalar(fbx.emission_factor, 1.f));
		out.emissive[2] *= MapScalar(pbr.emission_factor, MapScalar(fbx.emission_factor, 1.f));

		out.maps[0] = MakeTextureSlot(baseColor, true, fbxPath, options, cache);
		out.maps[1] = MakeTextureSlot(pbr.roughness, false, fbxPath, options, cache);
		out.maps[2] = MakeTextureSlot(pbr.metalness, false, fbxPath, options, cache);
		out.maps[3] = MakeTextureSlot(PreferMap(pbr.normal_map, fbx.normal_map), false, fbxPath, options, cache);
		out.maps[4] = MakeTextureSlot(emission, true, fbxPath, options, cache);
		out.maps[5] = MakeTextureSlot(pbr.opacity, false, fbxPath, options, cache);
		out.maps[6] = MakeTextureSlot(specular, false, fbxPath, options, cache);
		return out;
	}

	void SetVertexPosition(Vertex& v, Vec3 p, FbxGpuFrameBaker::Options const& options) {
		p = RotateEulerDegrees(Hadamard(p, options.modelScale), options.modelRotationDegrees);
		p = Add(p, options.modelOffset);
		v.px = p.x; v.py = p.y; v.pz = p.z;
	}

	ufbx_vertex_vec2 const* FindUVSet(ufbx_mesh const& mesh, TextureSlot const& slot) {
		if (!slot.uvSet.empty()) {
			for (size_t i = 0; i < mesh.uv_sets.count; ++i) {
				auto const& uvSet = mesh.uv_sets.data[i];
				if (uvSet.name.length == slot.uvSet.size() && uvSet.name.data
					&& std::memcmp(uvSet.name.data, slot.uvSet.data(), slot.uvSet.size()) == 0)
					return &uvSet.vertex_uv;
			}
		}
		if (mesh.vertex_uv.exists) return &mesh.vertex_uv;
		if (mesh.uv_sets.count) return &mesh.uv_sets.data[0].vertex_uv;
		return nullptr;
	}

	std::array<float, 2> GetTextureUV(ufbx_mesh const& mesh, size_t corner, TextureSlot const& slot,
		FbxGpuFrameBaker::Options const& options) {
		if (!slot.enabled) return {};
		auto attr = FindUVSet(mesh, slot);
		if (!attr || !attr->exists) return {};
		auto uv = ufbx_get_vertex_vec2(attr, corner);
		auto transformed = ufbx_transform_position(&slot.uvToTexture, { uv.x, uv.y, 0.0 });
		auto v = static_cast<float>(transformed.y);
		if (options.flipTextureV) v = 1.f - v;
		return { static_cast<float>(transformed.x), v };
	}

	void BuildMaterialBatches(ufbx_scene const& scene, FbxGpuFrameBaker::Options const& options,
		std::filesystem::path const& fbxPath, std::vector<DrawBatch>& batches,
		std::map<MaterialKey, size_t>& batchByMaterial, TextureCache& textureCache) {
		for (size_t ni = 0; ni < scene.nodes.count; ++ni) {
			auto node = scene.nodes.data[ni];
			auto mesh = node->mesh;
			if (!mesh || mesh->faces.count == 0) continue;
			auto const& materials = node->materials.count ? node->materials : mesh->materials;
			for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
				auto materialIndex = mesh->face_material.count > fi ? mesh->face_material.data[fi] : 0u;
				MaterialKey key{ ni, materialIndex };
				if (batchByMaterial.contains(key)) continue;
				auto material = materialIndex < materials.count ? materials.data[materialIndex] : nullptr;
				DrawBatch batch;
				batch.nodeIndex = ni;
				batch.materialIndex = materialIndex;
				batch.surface = MakeSurfaceMaterial(material, fbxPath, options, textureCache);
				batch.hasTransparentPixels = batch.surface.baseColor[3] < 0.999f || batch.surface.opacity < 0.999f
					|| HasTransparentVertexColor(*mesh, materialIndex)
					|| (batch.surface.maps[0].gpu && batch.surface.maps[0].gpu->hasTransparentPixels)
					|| (batch.surface.maps[5].gpu && batch.surface.maps[5].gpu->hasTransparentPixels);
				batchByMaterial.emplace(key, batches.size());
				batches.emplace_back(std::move(batch));
			}
		}
	}

	void BuildGeometry(ufbx_scene const& scene, FbxGpuFrameBaker::Options const& options,
		std::vector<Vertex>& vertices, std::vector<uint32_t>* indices, Bounds3& bounds,
		std::vector<DrawBatch>& batches, std::map<MaterialKey, size_t> const& batchByMaterial) {
		vertices.clear();
		if (indices) indices->clear();
		std::vector<std::vector<uint32_t>> batchIndices;
		if (indices) batchIndices.resize(batches.size());
		for (size_t ni = 0; ni < scene.nodes.count; ++ni) {
			auto node = scene.nodes.data[ni];
			auto mesh = node->mesh;
			if (!mesh || !mesh->vertex_position.exists || mesh->faces.count == 0) continue;
			if (mesh->num_indices > UINT32_MAX - vertices.size()) throw std::runtime_error("FBX mesh exceeds 32-bit vertex indexing");
			auto baseVertex = static_cast<uint32_t>(vertices.size());
			vertices.resize(vertices.size() + mesh->num_indices);
			auto const& positionAttribute = mesh->skinned_position.exists ? mesh->skinned_position : mesh->vertex_position;
			auto const& normalAttribute = mesh->skinned_normal.exists ? mesh->skinned_normal : mesh->vertex_normal;
			std::vector<bool> assigned(mesh->num_indices);

			for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
				auto face = mesh->faces.data[fi];
				if (face.num_indices < 3) continue;
				auto materialIndex = mesh->face_material.count > fi ? mesh->face_material.data[fi] : 0u;
				auto batchIter = batchByMaterial.find({ ni, materialIndex });
				if (batchIter == batchByMaterial.end()) continue;
				auto batchIndex = batchIter->second;
				auto const& material = batches[batchIndex].surface;
				for (size_t corner = face.index_begin; corner < static_cast<size_t>(face.index_begin) + face.num_indices; ++corner) {
					auto& v = vertices[baseVertex + corner];
					auto rawPosition = ufbx_get_vertex_vec3(&positionAttribute, corner);
					auto pos = mesh->skinned_position.exists && !mesh->skinned_is_local
						? ToVec3(rawPosition) : TransformPosition(node->geometry_to_world, rawPosition);
					SetVertexPosition(v, pos, options);

					if (normalAttribute.exists) {
						auto rawNormal = ufbx_get_vertex_vec3(&normalAttribute, corner);
						auto n = mesh->skinned_normal.exists && !mesh->skinned_is_local
							? Normalize(ToVec3(rawNormal), "skinned normal") : TransformNormal(node->geometry_to_world, rawNormal);
					n = Normalize(RotateEulerDegrees({ n.x / options.modelScale.x, n.y / options.modelScale.y, n.z / options.modelScale.z }, options.modelRotationDegrees), "scaled normal");
						v.nx = n.x; v.ny = n.y; v.nz = n.z;
					}
					else v.nx = v.ny = v.nz = 0.f;
				std::array<float, 4> cornerColor{ 1.f, 1.f, 1.f, 1.f };
					if (mesh->vertex_color.exists) {
						auto vc = ufbx_get_vertex_vec4(&mesh->vertex_color, corner);
						cornerColor = { static_cast<float>(vc.x), static_cast<float>(vc.y), static_cast<float>(vc.z), static_cast<float>(vc.w) };
					}
					v.r = cornerColor[0]; v.g = cornerColor[1]; v.b = cornerColor[2]; v.a = cornerColor[3];
					for (size_t mapIndex = 0; mapIndex < material.maps.size(); ++mapIndex) {
						auto uv = GetTextureUV(*mesh, corner, material.maps[mapIndex], options);
						v.uv[mapIndex][0] = uv[0]; v.uv[mapIndex][1] = uv[1];
					}
					assigned[corner] = true;
				}
				if (!normalAttribute.exists) {
					auto c0 = vertices[baseVertex + face.index_begin];
					auto c1 = vertices[baseVertex + face.index_begin + 1];
					auto c2 = vertices[baseVertex + face.index_begin + 2];
					auto normal = Normalize(Cross(Sub({ c1.px, c1.py, c1.pz }, { c0.px, c0.py, c0.pz }),
						Sub({ c2.px, c2.py, c2.pz }, { c0.px, c0.py, c0.pz })), "face normal");
					for (size_t corner = face.index_begin; corner < static_cast<size_t>(face.index_begin) + face.num_indices; ++corner) {
						auto& v = vertices[baseVertex + corner];
						v.nx = normal.x; v.ny = normal.y; v.nz = normal.z;
					}
				}
				if (indices) {
					std::vector<uint32_t> triangleCorners((face.num_indices - 2) * 3);
					auto triangleCount = ufbx_triangulate_face(triangleCorners.data(), triangleCorners.size(), mesh, face);
					for (size_t i = 0; i < static_cast<size_t>(triangleCount) * 3; ++i)
						batchIndices[batchIndex].emplace_back(baseVertex + triangleCorners[i]);
				}
			}
			for (size_t corner = 0; corner < mesh->num_indices; ++corner) {
				if (!assigned[corner]) continue;
				auto& v = vertices[baseVertex + corner];
				if (v.nx == 0.f && v.ny == 0.f && v.nz == 0.f) {
					// Rare files without normals: the requested ufbx option normally generates them.
					v.ny = 1.f;
				}
				auto p = Vec3{ v.px, v.py, v.pz };
				bounds.min.x = std::min(bounds.min.x, p.x); bounds.min.y = std::min(bounds.min.y, p.y); bounds.min.z = std::min(bounds.min.z, p.z);
				bounds.max.x = std::max(bounds.max.x, p.x); bounds.max.y = std::max(bounds.max.y, p.y); bounds.max.z = std::max(bounds.max.z, p.z);
			}
		}
		if (indices) {
			for (size_t batchIndex = 0; batchIndex < batches.size(); ++batchIndex) {
				auto& batch = batches[batchIndex];
				if (indices->size() > UINT32_MAX || batchIndices[batchIndex].size() > UINT32_MAX - indices->size())
					throw std::runtime_error("FBX material draw data exceeds D3D11 indexed draw limits");
				batch.startIndex = static_cast<uint32_t>(indices->size());
				batch.indexCount = static_cast<uint32_t>(batchIndices[batchIndex].size());
				indices->insert(indices->end(), batchIndices[batchIndex].begin(), batchIndices[batchIndex].end());
			}
		}
	}

	uint32_t EffectiveTextureMask(SurfaceMaterial const& surface, FbxGpuFrameBaker::Options const& options) {
		if (!options.useFbxMaterials || !options.useFbxTextures) return 0;
		uint32_t mask{};
		for (size_t i = 0; i < surface.maps.size(); ++i) {
			auto const& map = surface.maps[i];
			if (map.enabled && map.gpu) mask |= 1u << i;
		}
		return mask;
	}

	MaterialConstants MakeMaterialConstants(DrawBatch const& batch, FbxGpuFrameBaker::Options const& options) {
		MaterialConstants constants{};
		auto const& surface = batch.surface;
		std::copy(surface.baseColor.begin(), surface.baseColor.end(), constants.baseColor);
		constants.surface[0] = std::clamp(surface.roughness, 0.04f, 1.f);
		constants.surface[1] = std::clamp(surface.metalness, 0.f, 1.f);
		constants.surface[2] = std::clamp(surface.opacity, 0.f, 1.f);
		constants.surface[3] = options.normalMapScale;
		std::copy(surface.specular.begin(), surface.specular.end(), constants.specular);
		std::copy(surface.emissive.begin(), surface.emissive.end(), constants.emissive);
		if (!options.useFbxMaterials) {
			std::fill(std::begin(constants.baseColor), std::end(constants.baseColor), 1.f);
			constants.surface[0] = std::sqrt(2.f / (options.shininess + 2.f));
			constants.surface[1] = 0.f;
			constants.surface[2] = 1.f;
			std::fill(std::begin(constants.specular), std::end(constants.specular), 1.f);
			std::fill(std::begin(constants.emissive), std::end(constants.emissive), 0.f);
		}
		auto textureMask = EffectiveTextureMask(surface, options);
		for (size_t i = 0; i < surface.maps.size(); ++i) {
			if (!(textureMask & (1u << i))) continue;
			if (i < 4) constants.maps0[i] = 1.f;
			else if (i < 6) constants.maps1[i - 4] = 1.f;
			else constants.maps2[0] = 1.f;
		}
		constants.maps1[2] = options.alphaClip ? 1.f : 0.f;
		constants.maps1[3] = options.alphaCutoff;
		return constants;
	}

	CameraConstants MakeCameraConstants(FbxGpuFrameBaker::Options const& options, Bounds3 const& bounds, float cameraAspect) {
		auto const& camera = options.camera;
		auto fovY = camera.verticalFovDegrees * std::numbers::pi_v<float> / 180.f;
		auto target = camera.target;
		auto eye = camera.position;
		if (camera.autoFrame) {
			auto center = Mul(Add(bounds.min, bounds.max), 0.5f);
			auto radius = std::max(1e-4f, Length(Mul(Sub(bounds.max, bounds.min), 0.5f)));
			target = Add(center, camera.target);
			auto direction = Sub(camera.position, camera.target);
			if (Length(direction) < 1e-6f) direction = { 4.f, 3.f, 6.f };
			direction = Normalize(direction, "camera position");
			auto halfFovY = fovY * 0.5f;
			auto halfFovX = std::atan(std::tan(halfFovY) * cameraAspect);
			auto limitingHalfFov = std::min(halfFovY, halfFovX);
			auto distance = radius * camera.frameMargin / std::sin(limitingHalfFov);
			eye = Add(target, Mul(direction, distance));
		}
		auto view = LookAtRH(eye, target, camera.up);
		auto projection = PerspectiveFovRH(fovY, cameraAspect, camera.nearPlane, camera.farPlane);
		CameraConstants constants{};
		constants.viewProjection = Multiply(view, projection);
		constants.cameraPosition[0] = eye.x; constants.cameraPosition[1] = eye.y; constants.cameraPosition[2] = eye.z;
		auto light = Normalize(options.lightDirection, "light direction");
		constants.lightDirection[0] = light.x; constants.lightDirection[1] = light.y; constants.lightDirection[2] = light.z;
		constants.ambient[0] = options.ambientColor.x * options.ambientIntensity;
		constants.ambient[1] = options.ambientColor.y * options.ambientIntensity;
		constants.ambient[2] = options.ambientColor.z * options.ambientIntensity;
		constants.diffuse[0] = options.diffuseColor.x * options.diffuseIntensity;
		constants.diffuse[1] = options.diffuseColor.y * options.diffuseIntensity;
		constants.diffuse[2] = options.diffuseColor.z * options.diffuseIntensity;
		constants.specular[0] = options.specularColor.x;
		constants.specular[1] = options.specularColor.y;
		constants.specular[2] = options.specularColor.z;
		constants.specular[3] = options.specularIntensity;
		constants.renderSettings[0] = options.lightingEnabled ? 1.f : 0.f;
		constants.renderSettings[1] = options.exposure;
		constants.renderSettings[2] = options.toneMapping ? 1.f : 0.f;
		constants.pointLightCount[0] = static_cast<float>(options.pointLightCount);
		for (size_t i = 0; i < options.pointLightCount; ++i) {
			auto const& point = options.pointLights[i];
			constants.pointLightPositionRange[i][0] = point.position.x;
			constants.pointLightPositionRange[i][1] = point.position.y;
			constants.pointLightPositionRange[i][2] = point.position.z;
			constants.pointLightPositionRange[i][3] = point.range;
			constants.pointLightColorIntensity[i][0] = point.color.x;
			constants.pointLightColorIntensity[i][1] = point.color.y;
			constants.pointLightColorIntensity[i][2] = point.color.z;
			constants.pointLightColorIntensity[i][3] = point.intensity;
		}
		return constants;
	}

	void MakeTargets(GpuTargets& targets, int32_t width, int32_t height, uint32_t samples) {
		auto device = xx::DX11GetDevice();
		if (!device) throw std::runtime_error("GPU FBX baking requires an initialized D3D11 device");
		if (samples > 1) {
			UINT colorLevels{}, depthLevels{};
			if (FAILED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, samples, &colorLevels))
				|| FAILED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, samples, &depthLevels))
				|| colorLevels == 0 || depthLevels == 0) {
				throw std::runtime_error(std::format("D3D11 does not support {}x MSAA for the frame target", samples));
			}
		}
		D3D11_TEXTURE2D_DESC colorDesc{};
		colorDesc.Width = width; colorDesc.Height = height; colorDesc.MipLevels = 1; colorDesc.ArraySize = 1;
		colorDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		colorDesc.SampleDesc.Count = samples;
		colorDesc.Usage = D3D11_USAGE_DEFAULT;
		colorDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
		auto hr = device->CreateTexture2D(&colorDesc, nullptr, &targets.color);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 color target for FBX baking");
		hr = device->CreateRenderTargetView(targets.color.Get(), nullptr, &targets.rtv);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 color view for FBX baking");

		D3D11_TEXTURE2D_DESC depthDesc{};
		depthDesc.Width = width; depthDesc.Height = height; depthDesc.MipLevels = 1; depthDesc.ArraySize = 1;
		depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		depthDesc.SampleDesc.Count = samples;
		depthDesc.Usage = D3D11_USAGE_DEFAULT;
		depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		hr = device->CreateTexture2D(&depthDesc, nullptr, &targets.depth);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 depth target for FBX baking");
		hr = device->CreateDepthStencilView(targets.depth.Get(), nullptr, &targets.dsv);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 depth view for FBX baking");
	}

	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> MakeDepthState() {
		D3D11_DEPTH_STENCIL_DESC desc{};
		desc.DepthEnable = TRUE;
		desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
		desc.DepthFunc = D3D11_COMPARISON_LESS;
		Microsoft::WRL::ComPtr<ID3D11DepthStencilState> state;
		auto hr = xx::DX11GetDevice()->CreateDepthStencilState(&desc, &state);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 depth state for FBX baking");
		return state;
	}

	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> MakeTransparentDepthState() {
		D3D11_DEPTH_STENCIL_DESC desc{};
		desc.DepthEnable = TRUE;
		desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
		Microsoft::WRL::ComPtr<ID3D11DepthStencilState> state;
		auto hr = xx::DX11GetDevice()->CreateDepthStencilState(&desc, &state);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 transparent depth state for FBX baking");
		return state;
	}

	Microsoft::WRL::ComPtr<ID3D11BlendState> MakeAlphaBlendState() {
		D3D11_BLEND_DESC desc{};
		desc.RenderTarget[0].BlendEnable = TRUE;
		desc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
		desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
		desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
		desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
		desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		Microsoft::WRL::ComPtr<ID3D11BlendState> state;
		auto hr = xx::DX11GetDevice()->CreateBlendState(&desc, &state);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 alpha blend state for FBX baking");
		return state;
	}

	Microsoft::WRL::ComPtr<ID3D11RasterizerState> MakeRasterizerState(bool cullBackFaces, bool multisample) {
		D3D11_RASTERIZER_DESC desc{};
		desc.FillMode = D3D11_FILL_SOLID;
		desc.CullMode = cullBackFaces ? D3D11_CULL_BACK : D3D11_CULL_NONE;
		desc.DepthClipEnable = TRUE;
		desc.MultisampleEnable = multisample;
		Microsoft::WRL::ComPtr<ID3D11RasterizerState> state;
		auto hr = xx::DX11GetDevice()->CreateRasterizerState(&desc, &state);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 rasterizer state for FBX baking");
		return state;
	}

	Microsoft::WRL::ComPtr<ID3D11Buffer> MakeIndexBuffer(std::vector<uint32_t> const& indices) {
		if (indices.empty() || indices.size() > UINT_MAX / sizeof(uint32_t)) throw std::runtime_error("FBX index buffer size is invalid");
		D3D11_BUFFER_DESC desc{};
		desc.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
		D3D11_SUBRESOURCE_DATA data{};
		data.pSysMem = indices.data();
		Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
		auto hr = xx::DX11GetDevice()->CreateBuffer(&desc, &data, &buffer);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 FBX index buffer");
		return buffer;
	}

	void SetLetterboxViewport(int32_t width, int32_t height, float aspect) {
		auto targetAspect = static_cast<float>(width) / height;
		D3D11_VIEWPORT viewport{};
		if (targetAspect > aspect) {
			viewport.Height = static_cast<float>(height);
			viewport.Width = viewport.Height * aspect;
			viewport.TopLeftX = (width - viewport.Width) * 0.5f;
		} else {
			viewport.Width = static_cast<float>(width);
			viewport.Height = viewport.Width / aspect;
			viewport.TopLeftY = (height - viewport.Height) * 0.5f;
		}
		viewport.MinDepth = 0.f; viewport.MaxDepth = 1.f;
		xx::DX11GetContext()->RSSetViewports(1, &viewport);
	}
}

struct FbxGpuFrameBaker::Impl {
	std::filesystem::path path;
	std::string animationName;
	uint32_t framesPerSecond{};
	std::vector<std::vector<Vertex>> sampledVertices;
	std::vector<uint32_t> indices;
	std::vector<DrawBatch> drawBatches;
	TextureCache textureCache;
	std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> source{ nullptr, ufbx_free_scene };
	ufbx_anim const* animation{};
	double animationStart{}, animationDuration{}, animationTime{}, evaluatedTime{};
	FbxGpuFrameBaker::Options sampleOptions;
	std::map<MaterialKey, size_t> batchByMaterial;
	std::vector<Vertex> realtimeVertices;

	// 0: general material, 1: base-color texture only. Compile each on first use.
	std::array<bool, 2> pipelineReady{};
	std::array<xx::DX11Pipeline, 2> pipelines;
	Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer;
	Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthState, transparentDepthState;
	Microsoft::WRL::ComPtr<ID3D11BlendState> alphaBlendState;
	std::array<Microsoft::WRL::ComPtr<ID3D11RasterizerState>, 4> rasterizerStates;
	xx::Shared<xx::GLTexture> previewTarget;
	GpuTargets renderTargets;
	int32_t targetWidth{}, targetHeight{};
	uint32_t targetSamples{};
	xx::FrameBuffer frameBuffer;
	bool frameBufferReady{};
};

static std::unique_ptr<FbxGpuFrameBaker::Impl> LoadAssetImpl(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	FbxGpuFrameBaker::BakeOptions const& bakeOptions) {
	auto const& options = bakeOptions.render;
	if (bakeOptions.framesPerSecond == 0 || bakeOptions.framesPerSecond > 120)
		throw std::invalid_argument("GPU FBX FPS must be between 1 and 120");
	if (bakeOptions.maxFrames > 4096) throw std::invalid_argument("GPU FBX max frame count must be between 1 and 4096");
	if (options.maxAnisotropy < 1 || options.maxAnisotropy > 16) throw std::invalid_argument("Texture anisotropy must be between 1 and 16");
	auto asset = std::make_unique<FbxGpuFrameBaker::Impl>();
	asset->path = fbxPath;
	asset->animationName = animationName;
	asset->framesPerSecond = bakeOptions.framesPerSecond;
	BakerLog(std::format("Load begin: fbx='{}' animation='{}' fps={}", fbxPath.string(), animationName, bakeOptions.framesPerSecond));

	ufbx_error error{};
	ufbx_load_opts loadOpts{};
	loadOpts.generate_missing_normals = true;
	loadOpts.use_blender_pbr_material = true;
	auto nativePath = fbxPath.string();
	auto source = std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)>(
		ufbx_load_file(nativePath.c_str(), &loadOpts, &error), ufbx_free_scene);
	if (!source) throw std::runtime_error(std::format("Could not load FBX '{}': {}", nativePath, FormatUfbxError(error)));
	BakerLog(std::format("FBX loaded: nodes={} materials={} textures={} animations={}",
		source->nodes.count, source->materials.count, source->textures.count, source->anim_stacks.count));
	std::string animationNameCopy(animationName);
	bool staticPose = animationNameCopy.empty() && source->anim_stacks.count == 0;
	auto stack = staticPose ? nullptr : ufbx_find_anim_stack(source.get(), animationNameCopy.c_str());
	if (!stack && !staticPose) {
		std::string available;
		for (size_t i = 0; i < source->anim_stacks.count; ++i) {
			if (!available.empty()) available += ", ";
			auto const& name = source->anim_stacks.data[i]->name;
			available.append(name.data, name.length);
		}
		throw std::runtime_error(std::format("Animation '{}' not found in '{}'. Available: {}", animationNameCopy,
			nativePath, available.empty() ? "(none)" : available));
	}
	double duration{};
	uint32_t frameCount{ 1 };
	if (stack) {
		duration = stack->time_end - stack->time_begin;
		if (!(duration > 0.0) || !std::isfinite(duration))
			throw std::runtime_error(std::format("Animation '{}' in '{}' has no duration", animationNameCopy, nativePath));
		auto requestedFrames = std::ceil(duration * bakeOptions.framesPerSecond);
		if (!std::isfinite(requestedFrames)) throw std::runtime_error("FBX animation duration is too large to bake");
		auto frameLimit = bakeOptions.maxFrames ? bakeOptions.maxFrames : 240u;
		frameCount = static_cast<uint32_t>(std::clamp(requestedFrames, 1.0, static_cast<double>(frameLimit)));
	}
	BakerLog(staticPose ? "static pose selected: no FBX animation stacks" : std::format("animation ready: duration={:.4f}s frames={}", duration, frameCount));

	BakerLog("material extraction begin");
	std::map<MaterialKey, size_t> batchByMaterial;
	BuildMaterialBatches(*source, options, fbxPath, asset->drawBatches, batchByMaterial, asset->textureCache);
	BakerLog(std::format("material extraction done: draw batches={} decoded textures={}",
		asset->drawBatches.size(), asset->textureCache.size()));
	auto transparentBatches = std::count_if(asset->drawBatches.begin(), asset->drawBatches.end(),
		[](DrawBatch const& batch) { return batch.hasTransparentPixels; });
	BakerLog(std::format("material depth passes: opaque={} transparent={}",
		asset->drawBatches.size() - transparentBatches, transparentBatches));

	auto sampleOptions = options;
	sampleOptions.modelScale = { 1.f, 1.f, 1.f };
	sampleOptions.modelOffset = {};
	sampleOptions.modelRotationDegrees = {};
	asset->sampledVertices.reserve(frameCount);
	Bounds3 unusedBounds;
	uint64_t sampledVertexBytes{};
	ufbx_evaluate_opts evaluateOpts{};
	evaluateOpts.evaluate_skinning = true;
	for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
		if (frameIndex == 0 || frameIndex + 1 == frameCount || frameIndex % 24 == 0)
			BakerLog(std::format("sampling animation frame {}/{}", frameIndex + 1, frameCount));
		std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> evaluated(nullptr, ufbx_free_scene);
		ufbx_scene const* sampleScene = source.get();
		if (stack) {
			ufbx_error evalError{};
			auto time = stack->time_begin + std::min<double>(frameIndex / static_cast<double>(bakeOptions.framesPerSecond), duration);
			evaluated.reset(ufbx_evaluate_scene(source.get(), stack->anim, time, &evaluateOpts, &evalError));
			if (!evaluated) throw std::runtime_error(std::format("Could not evaluate '{}': {}", animationNameCopy, FormatUfbxError(evalError)));
			sampleScene = evaluated.get();
		}
		asset->sampledVertices.emplace_back();
		BuildGeometry(*sampleScene, sampleOptions, asset->sampledVertices.back(), frameIndex == 0 ? &asset->indices : nullptr,
			unusedBounds, asset->drawBatches, batchByMaterial);
		auto const& vertices = asset->sampledVertices.back();
		if (vertices.size() > UINT_MAX) throw std::runtime_error("FBX geometry exceeds D3D11 draw limits");
		sampledVertexBytes += static_cast<uint64_t>(vertices.size()) * sizeof(Vertex);
		if (sampledVertexBytes > 512ull * 1024 * 1024)
			throw std::runtime_error("Baked vertex samples exceed the 512 MiB staging-memory limit; lower FPS or use a smaller mesh");
	}
	if (asset->indices.empty() || asset->sampledVertices.empty() || asset->sampledVertices.front().empty())
		throw std::runtime_error(std::format("FBX '{}' contains no renderable triangles", nativePath));
	if (asset->sampledVertices.front().size() > UINT_MAX || asset->indices.size() > UINT_MAX)
		throw std::runtime_error("FBX geometry exceeds D3D11 draw limits");
	BakerLog(std::format("Load done: frames={} vertices/frame={} indices={} textures={}",
		asset->sampledVertices.size(), asset->sampledVertices.front().size(), asset->indices.size(), asset->textureCache.size()));
	asset->animation = stack ? stack->anim : nullptr;
	asset->animationStart = stack ? stack->time_begin : 0.0;
	asset->animationDuration = duration;
	asset->sampleOptions = sampleOptions;
	asset->batchByMaterial = std::move(batchByMaterial);
	asset->realtimeVertices = asset->sampledVertices.front();
	asset->source = std::move(source);
	return asset;
}

static std::vector<xx::Frame> BakeLoadedImpl(
	FbxGpuFrameBaker::Impl& asset,
	FbxGpuFrameBaker::Options const& options,
	std::optional<uint32_t> onlyFrame,
	std::vector<Vertex> const* realtimeVertices = nullptr) try {
	BakerLog(std::format("Bake begin: fbx='{}' animation='{}' fps={} size={}x{} msaa={} materials={} textures={}",
		asset.path.string(), asset.animationName, asset.framesPerSecond, options.width, options.height,
		options.msaaSamples, options.useFbxMaterials ? 1 : 0, options.useFbxTextures ? 1 : 0));
	if (options.framesPerSecond == 0 || options.framesPerSecond > 120) throw std::invalid_argument("GPU FBX FPS must be between 1 and 120");
	if (options.maxFrames > 4096) throw std::invalid_argument("GPU FBX max frame count must be between 1 and 4096");
	if (options.width < 16 || options.height < 16 || options.width > 4096 || options.height > 4096) throw std::invalid_argument("GPU FBX output size must be between 16 and 4096 pixels");
	if (options.msaaSamples != 1 && options.msaaSamples != 2 && options.msaaSamples != 4 && options.msaaSamples != 8) throw std::invalid_argument("MSAA sample count must be 1, 2, 4, or 8");
	if (!(options.camera.verticalFovDegrees > 1.f && options.camera.verticalFovDegrees < 179.f) || !std::isfinite(options.camera.verticalFovDegrees)) throw std::invalid_argument("Camera vertical FOV must be between 1 and 179 degrees");
	if (!(options.camera.nearPlane > 0.f && options.camera.farPlane > options.camera.nearPlane)
		|| !std::isfinite(options.camera.nearPlane) || !std::isfinite(options.camera.farPlane)) throw std::invalid_argument("Camera clipping planes are invalid");
	if (!(options.camera.frameMargin >= 0.5f) || !std::isfinite(options.camera.frameMargin)) throw std::invalid_argument("Camera frame margin must be at least 0.5");
	if (options.camera.aspectRatio < 0.f || !std::isfinite(options.camera.aspectRatio)) throw std::invalid_argument("Camera aspect ratio must be zero or positive");
	if (options.pointLightCount > options.pointLights.size()) throw std::invalid_argument("GPU FBX baker supports at most four point lights");
	if (options.maxAnisotropy < 1 || options.maxAnisotropy > 16) throw std::invalid_argument("Texture anisotropy must be between 1 and 16");
	if (!(options.alphaCutoff >= 0.f && options.alphaCutoff <= 1.f) || !std::isfinite(options.alphaCutoff)
		|| !(options.normalMapScale >= 0.f) || !std::isfinite(options.normalMapScale))
		throw std::invalid_argument("Material alpha cutoff and normal scale are invalid");
	if (!std::isfinite(options.modelScale.x) || !std::isfinite(options.modelScale.y) || !std::isfinite(options.modelScale.z)
		|| std::abs(options.modelScale.x) < 1e-6f || std::abs(options.modelScale.y) < 1e-6f || std::abs(options.modelScale.z) < 1e-6f)
		throw std::invalid_argument("Model scale components must be finite and nonzero");
	if (!(options.exposure >= 0.f) || !(options.shininess > 0.f) || !(options.specularIntensity >= 0.f)) throw std::invalid_argument("Lighting and exposure parameters are invalid");
	for (auto c : options.background) if (!std::isfinite(c) || c < 0.f || c > 1.f) throw std::invalid_argument("Background components must be in [0, 1]");
	auto finiteVec = [](Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
	if (!finiteVec(options.camera.position) || !finiteVec(options.camera.target) || !finiteVec(options.camera.up)
		|| !finiteVec(options.modelOffset) || !finiteVec(options.modelRotationDegrees) || !finiteVec(options.lightDirection)
		|| !finiteVec(options.ambientColor) || !finiteVec(options.diffuseColor) || !finiteVec(options.specularColor)
		|| !std::isfinite(options.ambientIntensity) || !std::isfinite(options.diffuseIntensity)
		|| !std::isfinite(options.specularIntensity) || !std::isfinite(options.shininess) || !std::isfinite(options.exposure))
		throw std::invalid_argument("Camera, transform, and lighting parameters must be finite");
	for (size_t i = 0; i < options.pointLightCount; ++i) {
		auto const& light = options.pointLights[i];
		if (!finiteVec(light.position) || !finiteVec(light.color) || !std::isfinite(light.intensity)
			|| !std::isfinite(light.range) || light.intensity < 0.f || light.range <= 0.f)
			throw std::invalid_argument("Point light position, color, intensity, or range is invalid");
	}

	if (asset.sampledVertices.empty() || asset.indices.empty()) throw std::logic_error("GPU FBX baker has no loaded animation data");
	auto const& sampledVertices = asset.sampledVertices;
	auto const& indices = asset.indices;
	auto const& drawBatches = asset.drawBatches;
	auto const& textureCache = asset.textureCache;
	auto firstSample = onlyFrame ? (*onlyFrame % static_cast<uint32_t>(sampledVertices.size())) : 0u;
	auto frameCount = onlyFrame || realtimeVertices ? 1 : static_cast<int32_t>(sampledVertices.size());
	auto sampleAt = [&](uint32_t index) -> std::vector<Vertex> const& {
		return realtimeVertices ? *realtimeVertices : sampledVertices[index];
	};
	Bounds3 bounds;
	auto accumulateBounds = [&](Vertex const& v) {
		bounds.min.x = std::min(bounds.min.x, v.px); bounds.min.y = std::min(bounds.min.y, v.py); bounds.min.z = std::min(bounds.min.z, v.pz);
		bounds.max.x = std::max(bounds.max.x, v.px); bounds.max.y = std::max(bounds.max.y, v.py); bounds.max.z = std::max(bounds.max.z, v.pz);
	};
	for (int32_t outputIndex = 0; outputIndex < frameCount; ++outputIndex) {
		auto sampleIndex = firstSample + static_cast<uint32_t>(outputIndex);
		auto const& sample = sampleAt(sampleIndex);
		for (auto index : indices) {
			auto const& v = sample[index];
			auto p = RotateEulerDegrees(Hadamard({ v.px, v.py, v.pz }, options.modelScale), options.modelRotationDegrees);
			p = Add(p, options.modelOffset);
			Vertex transformed = v;
			transformed.px = p.x; transformed.py = p.y; transformed.pz = p.z;
			accumulateBounds(transformed);
		}
	}
	BakerLog(std::format("Bake source ready: frames={} vertices/frame={} indices={} textures={}",
		frameCount, sampledVertices.front().size(), indices.size(), textureCache.size()));
	auto textureBytes = static_cast<uint64_t>(options.width) * options.height * 4 * frameCount;
	if (textureBytes > 768ull * 1024 * 1024) throw std::runtime_error("Baked frame textures exceed the 768 MiB limit; lower resolution or FPS");

	auto aspect = options.camera.aspectRatio > 0.f ? options.camera.aspectRatio : static_cast<float>(options.width) / options.height;
	// Validate camera vectors before the render loop.
	Normalize(options.camera.up, "camera up");
	auto cameraConstants = MakeCameraConstants(options, bounds, aspect);
	BakerLog("creating render states");
	if (!asset.depthState) asset.depthState = MakeDepthState();
	if (!asset.transparentDepthState) asset.transparentDepthState = MakeTransparentDepthState();
	if (!asset.alphaBlendState) asset.alphaBlendState = MakeAlphaBlendState();
	auto& depthState = asset.depthState;
	auto& transparentDepthState = asset.transparentDepthState;
	auto& alphaBlendState = asset.alphaBlendState;
	auto rasterizerIndex = (options.backfaceCulling ? 1u : 0u) | (options.msaaSamples > 1 ? 2u : 0u);
	auto& rasterizerState = asset.rasterizerStates[rasterizerIndex];
	if (!rasterizerState) rasterizerState = MakeRasterizerState(options.backfaceCulling, options.msaaSamples > 1);
	std::vector<uint8_t> batchPipelines(drawBatches.size());
	std::array<bool, 2> usedPipelines{};
	for (size_t i = 0; i < drawBatches.size(); ++i) {
		auto const& batch = drawBatches[i];
		if (!batch.indexCount) continue;
		auto singleBaseColor = options.shaderMode == FbxGpuFrameBaker::ShaderMode::Auto
			&& EffectiveTextureMask(batch.surface, options) == 1u;
		auto variant = singleBaseColor ? 1u : 0u;
		batchPipelines[i] = static_cast<uint8_t>(variant);
		usedPipelines[variant] = true;
		if (!asset.pipelineReady[variant]) {
			InitMaterialPipeline(asset.pipelines[variant], singleBaseColor);
			asset.pipelineReady[variant] = true;
		}
	}
	if (!usedPipelines[0] && !usedPipelines[1]) throw std::logic_error("GPU FBX model has no material draw batches");
	if (!asset.indexBuffer) asset.indexBuffer = MakeIndexBuffer(indices);
	// Upload the shared mesh and scene constants once, even for mixed materials.
	auto& uploadPipeline = asset.pipelines[usedPipelines[0] ? 0u : 1u];

	auto clearColor = xx::RGBA8{
		static_cast<uint8_t>(std::lround(options.background[0] * 255.f)),
		static_cast<uint8_t>(std::lround(options.background[1] * 255.f)),
		static_cast<uint8_t>(std::lround(options.background[2] * 255.f)),
		static_cast<uint8_t>(std::lround(options.background[3] * 255.f))
	};
	std::vector<xx::Frame> frames;
	frames.reserve(frameCount);
	if (!asset.frameBufferReady) {
		asset.frameBuffer.Init();
		asset.frameBufferReady = true;
	}
	if (asset.targetWidth != options.width || asset.targetHeight != options.height || asset.targetSamples != options.msaaSamples) {
		asset.renderTargets = {};
		asset.previewTarget.Reset();
		asset.targetWidth = options.width;
		asset.targetHeight = options.height;
		asset.targetSamples = options.msaaSamples;
		if (options.msaaSamples > 1) MakeTargets(asset.renderTargets, options.width, options.height, options.msaaSamples);
		else {
		D3D11_TEXTURE2D_DESC depthDesc{};
		depthDesc.Width = options.width; depthDesc.Height = options.height; depthDesc.MipLevels = 1; depthDesc.ArraySize = 1;
		depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; depthDesc.SampleDesc.Count = 1;
		depthDesc.Usage = D3D11_USAGE_DEFAULT; depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		auto hr = xx::DX11GetDevice()->CreateTexture2D(&depthDesc, nullptr, &asset.renderTargets.depth);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 depth target for FBX baking");
		hr = xx::DX11GetDevice()->CreateDepthStencilView(asset.renderTargets.depth.Get(), nullptr, &asset.renderTargets.dsv);
		if (FAILED(hr)) throw std::runtime_error("Could not create D3D11 depth view for FBX baking");
		}
	}
	auto& renderTargets = asset.renderTargets;
	BakerLog("frame rendering begin");
	int32_t renderedFrame{};
	for (int32_t sampleOffset = 0; sampleOffset < frameCount; ++sampleOffset) {
		auto sampleIndex = firstSample + static_cast<uint32_t>(sampleOffset);
		auto vertices = sampleAt(sampleIndex);
		for (auto& vertex : vertices) {
			auto p = RotateEulerDegrees(Hadamard({ vertex.px, vertex.py, vertex.pz }, options.modelScale), options.modelRotationDegrees);
			p = Add(p, options.modelOffset);
			vertex.px = p.x; vertex.py = p.y; vertex.pz = p.z;
			auto normal = RotateEulerDegrees({ vertex.nx / options.modelScale.x,
				vertex.ny / options.modelScale.y, vertex.nz / options.modelScale.z }, options.modelRotationDegrees);
			normal = Normalize(normal, "scaled normal");
			vertex.nx = normal.x; vertex.ny = normal.y; vertex.nz = normal.z;
		}
		if (renderedFrame == 0 || renderedFrame + 1 == frameCount || renderedFrame % 24 == 0)
			BakerLog(std::format("rendering frame {}/{}", sampleIndex + 1, sampledVertices.size()));
		std::vector<size_t> opaqueBatches;
		std::vector<std::pair<float, size_t>> transparentBatches;
		for (size_t batchIndex = 0; batchIndex < drawBatches.size(); ++batchIndex) {
			auto const& batch = drawBatches[batchIndex];
			if (!batch.indexCount) continue;
			if (!batch.hasTransparentPixels) {
				opaqueBatches.emplace_back(batchIndex);
				continue;
			}
			Vec3 center{};
			for (size_t index = batch.startIndex; index < static_cast<size_t>(batch.startIndex) + batch.indexCount; ++index) {
				auto const& vertex = vertices[indices[index]];
				center = Add(center, { vertex.px, vertex.py, vertex.pz });
			}
			center = Mul(center, 1.f / static_cast<float>(batch.indexCount));
			auto cameraPosition = Vec3{ cameraConstants.cameraPosition[0], cameraConstants.cameraPosition[1], cameraConstants.cameraPosition[2] };
			transparentBatches.emplace_back(Dot(Sub(center, cameraPosition), Sub(center, cameraPosition)), batchIndex);
		}
		std::sort(transparentBatches.begin(), transparentBatches.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
		auto target = realtimeVertices ? asset.previewTarget : xx::Shared<xx::GLTexture>{};
		if (!target) {
			target = xx::MakeShared<xx::GLTexture>();
			target->Make({ static_cast<float>(options.width), static_cast<float>(options.height) }, true);
			target->SetParm(xx::GL_LINEAR, xx::GL_CLAMP_TO_EDGE);
			if (realtimeVertices) asset.previewTarget = target;
		}

		auto context = xx::DX11GetContext();
		D3DStateRestore restoreState(context);
		asset.frameBuffer.DrawTo(target, clearColor, [&] {
			auto colorView = options.msaaSamples > 1 ? renderTargets.rtv.Get() : target->rtv.Get();
			context->OMSetRenderTargets(1, &colorView, renderTargets.dsv.Get());
			context->RSSetState(rasterizerState.Get());
			SetLetterboxViewport(options.width, options.height, aspect);
			if (options.msaaSamples > 1) context->ClearRenderTargetView(colorView, options.background.data());
			context->ClearDepthStencilView(renderTargets.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
			uploadPipeline.UpdateVertices(vertices.data(), static_cast<UINT>(vertices.size()));
			uploadPipeline.SetConstants(0, &cameraConstants, sizeof(cameraConstants));
			xx::DX11Pipeline* currentPipeline{};
			auto drawBatch = [&](size_t batchIndex, bool transparent) {
				auto const& batch = drawBatches[batchIndex];
				if (!batch.indexCount) return;
				auto variant = batchPipelines[batchIndex];
				auto& pipeline = asset.pipelines[variant];
				if (currentPipeline != &pipeline) {
					pipeline.vertexBuffer = uploadPipeline.vertexBuffer;
					pipeline.vertexCapacity = uploadPipeline.vertexCapacity;
					pipeline.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
					context->IASetIndexBuffer(asset.indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
					currentPipeline = &pipeline;
				}
				context->OMSetDepthStencilState(transparent ? transparentDepthState.Get() : depthState.Get(), 0);
				context->OMSetBlendState(transparent ? alphaBlendState.Get() : nullptr, nullptr, 0xffffffff);
				auto materialConstants = MakeMaterialConstants(batch, options);
				pipeline.SetConstants(1, &materialConstants, sizeof(materialConstants), false, true);
				std::array<ID3D11ShaderResourceView*, 7> resources{};
				std::array<ID3D11SamplerState*, 7> samplers{};
				auto resourceCount = variant == 1 ? 1u : static_cast<UINT>(resources.size());
				auto textureMask = EffectiveTextureMask(batch.surface, options);
				for (size_t i = 0; i < resourceCount; ++i) {
					auto const& map = batch.surface.maps[i];
					if (!(textureMask & (1u << i))) continue;
					resources[i] = map.srgb ? map.gpu->srgbView.Get() : map.gpu->linearView.Get();
					samplers[i] = map.gpu->sampler.Get();
				}
				context->PSSetShaderResources(0, resourceCount, resources.data());
				context->PSSetSamplers(0, resourceCount, samplers.data());
				pipeline.DrawIndexed(batch.indexCount, 1, batch.startIndex);
			};
			for (auto batchIndex : opaqueBatches) drawBatch(batchIndex, false);
			for (auto const& [depth, batchIndex] : transparentBatches) {
				(void)depth;
				drawBatch(batchIndex, true);
			}
		});
		if (options.msaaSamples > 1) context->ResolveSubresource(target->texture.Get(), 0, renderTargets.color.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		frames.emplace_back(std::move(target));
		++renderedFrame;
	}
	BakerLog(std::format("Bake done: frames={} textures={}", frames.size(), textureCache.size()));
	return frames;
}

catch (std::exception const& error) {
	BakerLog(std::format("Bake failed: {}", error.what()));
	XX_LOG_ERROR(std::format("FbxGpuFrameBaker::Bake failed: {}", error.what()));
	throw;
}
catch (...) {
	BakerLog("Bake failed: unknown exception");
	XX_LOG_ERROR("FbxGpuFrameBaker::Bake failed with an unknown exception");
	throw;
}

std::vector<xx::Frame> FbxGpuFrameBaker::Bake(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	Options const& options) {
	BakeOptions loadOptions;
	loadOptions.framesPerSecond = options.framesPerSecond;
	loadOptions.maxFrames = options.maxFrames;
	loadOptions.render = options;
	FbxGpuFrameBaker baker;
	baker.Load(fbxPath, animationName, loadOptions);
	return baker.Bake(options);
}

std::vector<xx::Frame> FbxGpuFrameBaker::Bake(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	BakeOptions const& options) {
	FbxGpuFrameBaker baker;
	baker.Load(fbxPath, animationName, options);
	return baker.Bake(options.render);
}

xx::Frame FbxGpuFrameBaker::BakeFrame(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	uint32_t frameIndex,
	Options options,
	Transform const& transform) {
	BakeOptions loadOptions;
	loadOptions.framesPerSecond = options.framesPerSecond;
	loadOptions.maxFrames = options.maxFrames;
	loadOptions.render = options;
	FbxGpuFrameBaker baker;
	baker.Load(fbxPath, animationName, loadOptions);
	return baker.BakeFrame(frameIndex, options, transform);
}

xx::Frame FbxGpuFrameBaker::BakeFrame(
	std::filesystem::path const& fbxPath,
	std::string_view animationName,
	uint32_t frameIndex,
	BakeOptions options,
	Transform const& transform) {
	FbxGpuFrameBaker baker;
	baker.Load(fbxPath, animationName, options);
	return baker.BakeFrame(frameIndex, options.render, transform);
}

FbxGpuFrameBaker::FbxGpuFrameBaker() = default;
FbxGpuFrameBaker::~FbxGpuFrameBaker() = default;
FbxGpuFrameBaker::FbxGpuFrameBaker(FbxGpuFrameBaker&&) noexcept = default;
FbxGpuFrameBaker& FbxGpuFrameBaker::operator=(FbxGpuFrameBaker&&) noexcept = default;

void FbxGpuFrameBaker::Load(std::filesystem::path const& fbxPath, std::string_view animationName,
	BakeOptions const& options) {
	Reset();
	try {
		impl = LoadAssetImpl(fbxPath, animationName, options);
	} catch (std::exception const& error) {
		BakerLog(std::format("Load failed: {}", error.what()));
		XX_LOG_ERROR(std::format("FbxGpuFrameBaker::Load failed: {}", error.what()));
		throw;
	} catch (...) {
		BakerLog("Load failed: unknown exception");
		XX_LOG_ERROR("FbxGpuFrameBaker::Load failed with an unknown exception");
		throw;
	}
}

void FbxGpuFrameBaker::Reset() noexcept {
	impl.reset();
}

bool FbxGpuFrameBaker::IsLoaded() const noexcept {
	return static_cast<bool>(impl);
}

uint32_t FbxGpuFrameBaker::FrameCount() const noexcept {
	return impl ? static_cast<uint32_t>(impl->sampledVertices.size()) : 0u;
}

std::vector<xx::Frame> FbxGpuFrameBaker::Bake(Options const& options) {
	if (!impl) throw std::logic_error("GPU FBX baker has no loaded model; call Load() first");
	return BakeLoadedImpl(*impl, options, std::nullopt);
}

xx::Frame FbxGpuFrameBaker::BakeFrame(uint32_t frameIndex, Options options, Transform const& transform) {
	if (!impl) throw std::logic_error("GPU FBX baker has no loaded model; call Load() first");
	options.modelRotationDegrees = transform.rotationDegrees;
	options.modelOffset = transform.translation;
	options.modelScale = transform.scale;
	auto frames = BakeLoadedImpl(*impl, options, frameIndex);
	if (frames.empty()) throw std::runtime_error("GPU FBX baker returned no frames");
	return std::move(frames.front());
}

bool FbxGpuFrameBaker::Update(double deltaSeconds) {
	if (!impl) throw std::logic_error("GPU FBX baker has no loaded model; call Load() first");
	if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0)
		throw std::invalid_argument("Animation delta seconds must be finite and nonnegative");
	if (impl->animationDuration == 0.0 || deltaSeconds == 0.0) return false;
	auto previousTime = impl->animationTime;
	// Reduce the delta before adding so even a very large finite step cannot overflow.
	Seek(previousTime + std::fmod(deltaSeconds, impl->animationDuration));
	return impl->animationTime != previousTime;
}

void FbxGpuFrameBaker::Seek(double timeSeconds) {
	if (!impl) throw std::logic_error("GPU FBX baker has no loaded model; call Load() first");
	if (!std::isfinite(timeSeconds)) throw std::invalid_argument("Animation time seconds must be finite");
	if (impl->animationDuration == 0.0) {
		impl->animationTime = 0.0;
		return;
	}
	auto time = std::fmod(timeSeconds, impl->animationDuration);
	if (time < 0.0) time += impl->animationDuration;
	impl->animationTime = time < impl->animationDuration ? time : 0.0;
}

double FbxGpuFrameBaker::AnimationTime() const noexcept {
	return impl ? impl->animationTime : 0.0;
}

double FbxGpuFrameBaker::AnimationDuration() const noexcept {
	return impl ? impl->animationDuration : 0.0;
}

xx::Frame FbxGpuFrameBaker::RenderFrame(Options options, Transform const& transform) {
	if (!impl) throw std::logic_error("GPU FBX baker has no loaded model; call Load() first");
	if (impl->animation && impl->evaluatedTime != impl->animationTime) {
		ufbx_evaluate_opts evaluateOptions{};
		evaluateOptions.evaluate_skinning = true;
		ufbx_error error{};
		auto evaluated = std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)>(
			ufbx_evaluate_scene(impl->source.get(), impl->animation,
				impl->animationStart + impl->animationTime, &evaluateOptions, &error), ufbx_free_scene);
		if (!evaluated) {
			auto message = std::format("Could not evaluate '{}': {}", impl->animationName, FormatUfbxError(error));
			XX_LOG_ERROR(message);
			throw std::runtime_error(message);
		}
		Bounds3 unusedBounds;
		BuildGeometry(*evaluated, impl->sampleOptions, impl->realtimeVertices, nullptr,
			unusedBounds, impl->drawBatches, impl->batchByMaterial);
		if (impl->realtimeVertices.size() != impl->sampledVertices.front().size())
			throw std::runtime_error("FBX animation changed the mesh topology");
		impl->evaluatedTime = impl->animationTime;
	}
	options.modelRotationDegrees = transform.rotationDegrees;
	options.modelOffset = transform.translation;
	options.modelScale = transform.scale;
	auto frames = BakeLoadedImpl(*impl, options, 0u, &impl->realtimeVertices);
	if (frames.empty()) throw std::runtime_error("GPU FBX renderer returned no frame");
	return std::move(frames.front());
}
