#pragma once

#include <functional>
#include <string>

#include <SFML/Graphics.hpp>

#include "core/config_reader.h"
#include "core/event_bus.h"
#include "ui/textbox.h"
#include "ui/ui_elements.h"
#include "ui/widget.h"

namespace ui {

class InputDialog : public Widget {
public:
  enum class Outcome {
    Retry,
    Dismiss,
    Accept,
  };

  struct Spec {
    ui::UIElements focus;

    std::string title;
    bool title_bold = false;
    bool mask = false;

    std::string message_prefix;
    std::string message_suffix;
    std::string payload_event;

    ui::UIElements return_focus = ui::UIElements::PDFView;
    bool refocus_on_accept = true;

    std::function<Outcome(const std::string &input)> onSubmit;
    std::function<void(core::EventBus &, const std::string &input, const std::string &payload)>
        onAccept;
    std::function<void(core::EventBus &)> onCancel;
  };

  InputDialog(
      const sf::Font &font_regular,
      const sf::Font &font_bold,
      core::EventBus &event_bus,
      ui::Textbox &textbox,
      const core::Config &config,
      Spec spec
  );

  void draw(sf::RenderTarget &window) const override;
  void update() override;
  void handleEvent(const sf::Event &event) override;
  bool getAndConsumeDrawFlag() override;

  void onResize(const sf::Vector2f &size);

private:
  void setPayload(const std::string &payload);
  void hide();
  void computeLayout();

private:
  core::EventBus &event_bus_;
  Spec spec_;

  sf::Text title_text_;
  sf::Text message_text_;
  ui::Textbox &textbox_;
  sf::RectangleShape display_area_;
  sf::RectangleShape input_bg_;

  sf::Vector2f window_size_{0.f, 0.f};
  std::string payload_;

  float dialog_height_{0.f};
  float title_height_{0.f};
  float message_height_{0.f};
  bool has_message_{false};

  static constexpr float dialog_width_ = 480.f;
  static constexpr float outer_padding_ = 16.f;
  static constexpr float row_gap_ = 12.f;
  static constexpr float input_height_ = 36.f;

  bool visible_{false};
};

} // namespace ui
