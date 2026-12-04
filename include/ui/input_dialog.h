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
    core::Events::Dialog payload_event{core::Events::Dialog::None};

    ui::UIElements return_focus = ui::UIElements::PDFView;
    bool refocus_on_accept = true;

    std::function<Outcome(const std::string &input)> onSubmit;
    std::function<void(core::EventBus &, const std::string &input, const std::string &payload)>
        onAccept;
    std::function<void(core::EventBus &)> onCancel;
  };

public:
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

  sf::Vector2f window_size_;
  std::string payload_;

  float dialog_height_{};
  float title_height_{};
  float message_height_{};
  bool has_message_{false};

  static constexpr float DIALOG_WIDTH_{480.f};
  static constexpr float OUTER_PADDING_{16.f};
  static constexpr float ROW_GAP_{12.f};
  static constexpr float INPUT_HEIGHT_{36.f};

  bool visible_{false};
};

} // namespace ui
