#pragma once
#include "xx_list.h"
#include "xx_ptr.h"
#include "xx_affine.h"
#include "xx_frame.h"
#include "xx_ui_utils.h"

namespace xx {
    struct Window;

    // For rich text labels.
    enum class VAligns : uint8_t {
        Top,
        Center,
        Bottom
    };

    enum class HAligns : uint8_t {
        Left,
        Center,
        Right
    };


    struct alignas(8) Node {
        static constexpr uint32_t cTypeId{ 0x00000001 };		    // Set typeId before initialization; Add and Make set it automatically.
        template<typename T, typename = std::enable_if_t<std::is_base_of_v<Node, T>>>
        constexpr bool IsBaseOf() const noexcept {
            static_assert(T::cTypeId != 0, "cTypeId must be nonzero");
            constexpr auto bits = (std::bit_width(T::cTypeId) + 3u) & ~3u;
            constexpr auto mask = std::uint32_t{0xFFFFFFFFu} >> (32u - bits);
            return (typeId & mask) == T::cTypeId;
        }

        List<Shared<Node>> children;
        Weak<Node> parent;											// Set by Make.
        Weak<Node> scissor;											// Set by the scroll view's MakeContent method.

        SimpleAffineTransform& trans() { return (SimpleAffineTransform&)worldScale; }
        XY worldScale{}, worldMinXY{};
        SimpleAffineTransform const& trans() const { return (SimpleAffineTransform&)worldScale; }

        XY position{}, anchor{ 0.5, 0.5 }, scale{ 1, 1 }, size{};
        XY worldMaxXY{}, worldSize{};								// World-space bounding box values, computed by FillTrans().

        uint32_t typeId{};											// Set by Make; other factory functions must set this field.
        int32_t indexAtParentChildren{ -1 };						// children[idx] == this
        int64_t z{};												// Global z value for event priority and draw batching.
        float alpha{ 1 };											// Used by logic and rendering.
        bool inParentArea{ true };									// Controls visibility checks against the parent's bounds; false for dropdown lists.
        bool visible{ true };										// false: do not draw
        bool culled{};                                             // Temporarily exclude this branch from drawing and input.
        bool enabled{ true };										// When false, suppress callbacks and use the dark appearance.
        bool selected{ false };										// draw: always highlight
        bool focused{ false };										// true: highlight
        bool hovered{ false };										// true: mouse is inside the control
        bool escHandler{ false };									// true for FindTopESCHandler
        bool isUIRoot{};
        VAligns valign{ VAligns::Center };							// only for ui_layouter
        // ...

        UIState GetState() const {
            if (!enabled) return UIState::Disabled;
            return focused || hovered || selected ? UIState::Highlight : UIState::Normal;
        }

        XY ToLocalPos(XY worldPos_);
        XY ToParentLocalPos(XY worldPos_);
        XY GetScaledSize() const;

        // Used by FillZNodes when collecting nodes for drawing.
        bool IsVisible() const;
        bool IsShown() const { return visible && !culled; }
        bool IsCulledInTree() const;
        bool PosInArea(XY pos_) const;
        bool PosInScissor(XY pos_) const;

        // True when node_ is this node or one of its descendants (walks the parent links).
        bool Owns(Node const* node_) const;

        // Apply local layout, then refresh transforms and drawing caches via TransUpdate.
        // Use the recursive form for composite controls or changes affecting descendants.
        void FillTransRecursive();
        void FillTrans();

        // Only set fields on this node and its descendants; call FillTransRecursive to apply them visually.
        void SetVisibleRecursive(bool visible_);
        void SetEnabledRecursive(bool enabled_);
        void SetAlphaRecursive(float alpha_);
        void SetScissorRecursive(Weak<Node> scissor_);

        template<typename Derived>
        Derived& InitDerived(int64_t z_ = 0, XY position_ = {}, XY anchor_ = {}, XY scale_ = { 1,1 }, XY size_ = {}) {
            assert(typeId == Derived::cTypeId);
            z = z_;
            position = position_;
            anchor = anchor_;
            scale = scale_;
            size = size_;
            FillTrans();
            return (Derived&)*this;
        }

        Node& Init(int64_t z_ = 0, XY position_ = {}, XY anchor_ = {}, XY scale_ = { 1,1 }, XY size_ = {});

        // for ui root node only
        Node& InitRoot(XY scale_);

        // Maximum ordinary Window children shown at once. Zero disables culling.
        // The next UpdateUILayout synchronizes the limit and direct z / visible edits.
        static constexpr uint32_t defaultWindowLimit = 100;
        void SetWindowLimit(uint32_t limit) { windowLimit = limit; }
        uint32_t GetWindowLimit() const { return windowLimit; }

        // Unsafe: a reference bound to the return value (e.g. auto& rtv = ...) may be invalidated when the children buffer is reallocated.
        template<typename T, typename = std::enable_if_t<std::is_base_of_v<Node, T>>>
        Shared<T>& Add(Shared<T> c) {
            assert(c);
            assert(!c->parent);
            c->typeId = T::cTypeId;
            c->parent = WeakFromThis(this);
            c->indexAtParentChildren = children.len;
            c->scissor = scissor;
            c->inParentArea = !size.IsZeroSimple();
            if constexpr (std::is_base_of_v<Window, T>) {
                c->culled = false;
                RegisterWindowParent();
            }
            return (Shared<T>&)children.Emplace(std::move(c));
        }

        // Unsafe: a reference bound to the return value (e.g. auto& rtv = ...) may be invalidated when the children buffer is reallocated.
        template<typename T, typename = std::enable_if_t<std::is_base_of_v<Node, T>>>
        Shared<T>& Make() {
            return Add(MakeShared<T>());
        }

        template<typename T, typename = std::enable_if_t<std::is_base_of_v<Node, T>>>
        T& At(int32_t idx_) {
            assert(children[idx_]->typeId == T::cTypeId);
            return *(T*)children[idx_].pointer;
        }

        void SetToUIHandler(bool handle);
        void SwapRemove();
        void Clear();
        void FindTopESCHandler(Node * &out, int64_t & minZ);

        // Recursively find the ESC handler with the highest z.
        // null: not found
        Node* FindTopESCHandler();
        virtual void HandleESC();								// Override if needed.
        virtual void OnDescendantMouseDown() {};
        // A clipped control yielded its left drag. The origin is in world coordinates.
        virtual void OnDescendantDrag(XY origin) {}
        void TryRegisterAutoUpdate();
        // Layout registration is independent of input updates and modal filtering.
        void TryRegisterLayoutUpdate();

        virtual int32_t Update() { return 0; };					// Return a nonzero value to unregister automatic updates.
        virtual void UpdateLayout() {};                    // Synchronize layout and hit testing without drawing or advancing input.
        // FillTrans calls this before computing world bounds. May adjust local size and children.
        // Do not call FillTrans on this node from here.
        virtual void ApplyLayout() {}
        virtual void TransUpdate() {};
        virtual void Draw() {};									// Submit drawing only; required state belongs in Update/UpdateLayout.
        virtual ~Node() {};

        void Resize(XY scale_);
        void Resize(XY position_, XY scale_);
        Node* FindFirstTypeId(uint32_t typeId_);

        template<typename T>
        T* FindFirstType() {
            return (T*)FindFirstTypeId(T::cTypeId);
        }

    private:
        friend struct GameBase;
        uint32_t windowLimit{ defaultWindowLimit };
        void RegisterWindowParent();
        bool UpdateWindowCulling();
    };


    struct MouseEventHandlerNode : Node {
        static constexpr uint32_t cTypeId{ 0x00000011 };

        int32_t indexAtUiGrid{ -1 };
        bool pressedInScissor{};

    protected:
        // Each interactive node tracks one effective state. Callbacks belong to the concrete controls.
        UIState lastState{ UIState::Unknown };

    public:
        virtual int32_t OnMouseDown(int32_t btnId_) { return 0; };	// return 1: swallow
        virtual int32_t OnMouseUp(int32_t btnId_) { return 0; };
        virtual int32_t OnMouseMove() { return 0; };
        virtual int32_t OnKey(int32_t key_, int32_t action_, int32_t mods_) { return 0; };
        virtual void OnChar(char32_t c_) {};
        virtual void OnKeyboardFocusLost() {};
        bool MousePosInArea() const;
        virtual void TransUpdate() override;
        ~MouseEventHandlerNode();
    };

    struct ZNode {
        decltype(Node::z) z;
        Node* n;
        Node* operator->() { return n; }
        inline static bool LessThanComparer(ZNode const& a, ZNode const& b) {
            return a.z < b.z;
        }
        inline static bool GreaterThanComparer(ZNode const& a, ZNode const& b) {
            return a.z > b.z;
        }
    };

    void FillZNodes(List<ZNode>& zns, Node* n, bool skipScissorContent = true);

    void OrderByZDrawAndClear(List<ZNode>& zns);

}
