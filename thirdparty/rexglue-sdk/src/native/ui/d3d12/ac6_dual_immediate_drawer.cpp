// AC6Recomp, E1.3: ImmediateDrawer doble (ver native/ui/ac6_vk_compose.h). Envuelve el de la aplicación
// (D3D12): cada textura se crea en los dos lados y, si el contexto es de grabación (Ac6RecordUIDrawContext),
// los draws se copian al Frame de la composición Vulkan en lugar de pintarse con D3D12. E5.4: sin dibujador interior
// (presentador sin D3D12) solo se graba para plume; con otros contextos no se pinta nada. Código propio.

#include <native/ui/ac6_vk_compose.h>
#include <native/ui/d3d12/ac6_record_ui_draw_context.h>
#include <native/ui/immediate_drawer.h>

#include <algorithm>
#include <cstring>

namespace ac6::vk::compose {
namespace {

class DualTexture final : public rex::ui::ImmediateTexture {
 public:
  DualTexture(uint32_t width, uint32_t height, std::unique_ptr<rex::ui::ImmediateTexture> inner, uint64_t id,
              bool linear, bool repeat)
      : ImmediateTexture(width, height), inner_(std::move(inner)), id_(id), linear_(linear), repeat_(repeat) {}
  ~DualTexture() override {
    if (id_) DestroyUiTexture(id_);
  }
  rex::ui::ImmediateTexture* inner() const { return inner_.get(); }
  uint64_t id() const { return id_; }
  bool linear() const { return linear_; }
  bool repeat() const { return repeat_; }

 private:
  std::unique_ptr<rex::ui::ImmediateTexture> inner_;
  uint64_t id_;
  bool linear_, repeat_;
};

class DualImmediateDrawer final : public rex::ui::ImmediateDrawer {
 public:
  explicit DualImmediateDrawer(std::unique_ptr<rex::ui::ImmediateDrawer> inner) : inner_(std::move(inner)) {}
  ~DualImmediateDrawer() override {
    if (inner_) inner_->SetPresenter(nullptr);
  }

  std::unique_ptr<rex::ui::ImmediateTexture> CreateTexture(uint32_t width, uint32_t height,
                                                           rex::ui::ImmediateTextureFilter filter,
                                                           bool is_repeated, const uint8_t* data) override {
    std::unique_ptr<rex::ui::ImmediateTexture> inner;
    if (inner_) {
      inner = inner_->CreateTexture(width, height, filter, is_repeated, data);
      if (!inner) return nullptr;
    }
    const uint64_t id = data ? CreateUiTexture(width, height, data) : 0;
    return std::make_unique<DualTexture>(width, height, std::move(inner), id,
                                         filter == rex::ui::ImmediateTextureFilter::kLinear, is_repeated);
  }

  void Begin(rex::ui::UIDrawContext& context, float coordinate_space_width,
             float coordinate_space_height) override {
    ImmediateDrawer::Begin(context, coordinate_space_width, coordinate_space_height);
    record_ = dynamic_cast<rex::ui::d3d12::Ac6RecordUIDrawContext*>(&context);
    if (!record_ && inner_) inner_->Begin(context, coordinate_space_width, coordinate_space_height);
  }

  void BeginDrawBatch(const rex::ui::ImmediateDrawBatch& batch) override {
    if (!record_) {
      if (inner_) inner_->BeginDrawBatch(batch);
      return;
    }
    batch_ = batch;
  }

  void Draw(const rex::ui::ImmediateDraw& draw) override {
    auto* texture = static_cast<DualTexture*>(draw.texture);
    if (!record_) {
      if (!inner_) return;
      rex::ui::ImmediateDraw inner_draw = draw;
      inner_draw.texture = texture ? texture->inner() : nullptr;
      inner_->Draw(inner_draw);
      return;
    }
    if (draw.count <= 0 || !batch_.vertices) return;
    uint32_t left, top, width, height;
    if (!ScissorToRenderTarget(draw, left, top, width, height)) return;
    Frame& frame = record_->frame();
    UiDraw out;
    out.first = uint32_t(frame.vertices.size());
    out.lines = draw.primitive_type == rex::ui::ImmediatePrimitiveType::kLines;
    if (texture) {
      out.texture = texture->id();
      out.linear = texture->linear();
      out.repeat = texture->repeat();
      if (!out.texture) return;  // textura sin datos: no se puede pintar en plume
    }
    out.scissor[0] = left;
    out.scissor[1] = top;
    out.scissor[2] = width;
    out.scissor[3] = height;
    out.inv_size[0] = 1.0f / coordinate_space_width();
    out.inv_size[1] = 1.0f / coordinate_space_height();
    for (int i = 0; i < draw.count; ++i) {
      int v;
      if (batch_.indices) {
        const int index = draw.index_offset + i;
        if (index >= batch_.index_count) break;
        v = draw.base_vertex + batch_.indices[index];
      } else {
        v = draw.base_vertex + draw.index_offset + i;
      }
      if (v < 0 || v >= batch_.vertex_count) continue;
      const rex::ui::ImmediateVertex& s = batch_.vertices[v];
      frame.vertices.push_back({s.x, s.y, s.u, s.v, s.color});
    }
    out.count = uint32_t(frame.vertices.size()) - out.first;
    if (out.count) frame.draws.push_back(out);
  }

  void EndDrawBatch() override {
    if (!record_) {
      if (inner_) inner_->EndDrawBatch();
      return;
    }
    batch_ = {};
  }

  void End() override {
    if (!record_ && inner_) inner_->End();
    record_ = nullptr;
    ImmediateDrawer::End();
  }

 protected:
  void OnLeavePresenter() override {
    if (inner_) inner_->SetPresenter(nullptr);
  }
  void OnEnterPresenter() override {
    if (inner_) inner_->SetPresenter(presenter());
  }

 private:
  std::unique_ptr<rex::ui::ImmediateDrawer> inner_;
  rex::ui::d3d12::Ac6RecordUIDrawContext* record_ = nullptr;
  rex::ui::ImmediateDrawBatch batch_;
};

}  // namespace

std::unique_ptr<rex::ui::ImmediateDrawer> WrapImmediateDrawer(std::unique_ptr<rex::ui::ImmediateDrawer> inner) {
  // E5.4: sin dibujador interior (presentador sin D3D12), solo para plume.
  return std::make_unique<DualImmediateDrawer>(std::move(inner));
}

}  // namespace ac6::vk::compose
