#include "ui/input_dialog.h"

#include <cmath>
#include <string>
#include <utility>

#include "utils/constants.h"
#include "utils/general.h"

namespace ui {

InputDialog::InputDialog(
    const graphics::FontLibrary &font_lib,
    core::EventBus &event_bus,
    ui::Textbox &textbox,
    const core::Config &config,
    Spec spec
)
    : event_bus_(event_bus), spec_(std::move(spec)),
      title_text_(
          spec_.title_bold ? font_lib.getSfFont(graphics::FontType::Bold)
                           : font_lib.getSfFont(graphics::FontType::Regular),
          spec_.title,
          utils::TEXT_SIZE
      ),
      message_text_(font_lib.getSfFont(graphics::FontType::Regular), "", utils::TEXT_SIZE - 2),
      textbox_(textbox) {
  title_text_.setFillColor(utils::hexToRGB(config.dialog_heading_text_color));
  message_text_.setFillColor(utils::hexToRGB(config.dialog_heading_text_color));

  computeLayout();

  display_area_.setFillColor(utils::hexToRGB(config.dialog_background_color));
  display_area_.setOutlineColor(utils::hexToRGB(config.dialog_outline_color));
  display_area_.setOutlineThickness(-utils::OUTLINE_THICKNESS);
  display_area_.setSize({DIALOG_WIDTH_, dialog_height_});

  input_bg_.setFillColor(utils::hexToRGB(config.dialog_textbox_background_color));
  input_bg_.setOutlineColor(utils::hexToRGB(config.dialog_textbox_outline_color));
  input_bg_.setOutlineThickness(-utils::OUTLINE_THICKNESS);
  input_bg_.setSize({DIALOG_WIDTH_ - 2.f * OUTER_PADDING_, INPUT_HEIGHT_});

  textbox_.setCursorSize({2.f, 20.f});
  textbox_.setMask(spec_.mask);
  textbox_.setTextColor(utils::hexToRGB(config.dialog_heading_text_color));
  textbox_.setHighlightColor(utils::hexToRGB(config.dialog_textbox_highlight_color));
  textbox_.setHighlightTextColor(utils::hexToRGB(config.dialog_highlight_text_color));

  setPayload("");

  if (spec_.payload_event != core::Events::Dialog::None) {
    event_bus_.subscribe<const std::string &>(spec_.payload_event, [this](const std::string &p) {
      setPayload(p);
    });
  }

  event_bus_.subscribe<ui::UIElements>(core::Events::UI::SetFocus, [this](ui::UIElements focus) {
    const bool was_visible = visible_;
    visible_ = focus == spec_.focus;

    if (visible_ != was_visible)
      draw_flag_ = true;

    if (visible_) {
      textbox_.reset();
      textbox_.startEditing();
      textbox_.show();
    }
  });
}

void InputDialog::setPayload(const std::string &payload) {
  payload_ = payload;

  const float max_width = DIALOG_WIDTH_ - 2.f * OUTER_PADDING_;
  const std::string &prefix = spec_.message_prefix;
  const std::string &suffix = spec_.message_suffix;
  constexpr std::size_t extra_trim = 5;

  std::string shown = payload_;
  message_text_.setString(prefix + shown + suffix);

  if (message_text_.getLocalBounds().size.x > max_width) {
    while (!shown.empty()) {
      message_text_.setString(prefix + shown + "..." + suffix);
      if (message_text_.getLocalBounds().size.x <= max_width)
        break;
      shown.pop_back();
    }

    shown.erase(shown.size() >= extra_trim ? shown.size() - extra_trim : 0);
    message_text_.setString(prefix + shown + "..." + suffix);
  }
  draw_flag_ = true;
}

void InputDialog::hide() {
  textbox_.reset();
  textbox_.stopEditing();
  textbox_.hide();
  draw_flag_ = true;
}

void InputDialog::computeLayout() {
  has_message_ = !spec_.message_prefix.empty() || !spec_.message_suffix.empty() ||
                 spec_.payload_event != core::Events::Dialog::None;
  title_height_ = std::ceil(title_text_.getFont().getLineSpacing(title_text_.getCharacterSize()));
  message_height_ = has_message_ ? std::ceil(message_text_.getFont().getLineSpacing(
                                       message_text_.getCharacterSize()
                                   ))
                                 : 0.f;

  dialog_height_ = OUTER_PADDING_ + title_height_;
  if (has_message_)
    dialog_height_ += ROW_GAP_ + message_height_;
  dialog_height_ += ROW_GAP_ + INPUT_HEIGHT_ + OUTER_PADDING_;
}

void InputDialog::draw(sf::RenderTarget &window) const {
  if (!visible_)
    return;

  window.draw(display_area_);
  window.draw(title_text_);
  if (has_message_)
    window.draw(message_text_);
  window.draw(input_bg_);
  textbox_.draw(window);
}

void InputDialog::update() {
  if (!visible_)
    return;

  textbox_.update();
}

void InputDialog::handleEvent(const sf::Event &event) {
  if (!visible_)
    return;

  if (const auto *key = event.getIf<sf::Event::KeyPressed>()) {
    if (key->code == sf::Keyboard::Key::Escape) {
      hide();
      payload_.clear();
      if (spec_.onCancel)
        spec_.onCancel(event_bus_);
      event_bus_.emit(core::Events::UI::SetFocus, spec_.return_focus);
      return;
    }

    if (key->code == sf::Keyboard::Key::Enter) {
      const std::string input = textbox_.getText();
      const Outcome outcome = spec_.onSubmit ? spec_.onSubmit(input) : Outcome::Accept;

      switch (outcome) {
      case Outcome::Retry:
        textbox_.reset();
        textbox_.startEditing();
        break;

      case Outcome::Dismiss:
        hide();
        payload_.clear();
        event_bus_.emit(core::Events::UI::SetFocus, spec_.return_focus);
        break;

      case Outcome::Accept:
        const std::string payload = payload_;
        hide();
        payload_.clear();
        if (spec_.refocus_on_accept)
          event_bus_.emit(core::Events::UI::SetFocus, spec_.return_focus);
        if (spec_.onAccept)
          spec_.onAccept(event_bus_, input, payload);
        break;
      }
      return;
    }
  }

  textbox_.handleEvent(event);
}

bool InputDialog::getAndConsumeDrawFlag() {
  const bool textbox = textbox_.getAndConsumeDrawFlag();
  const bool flag = draw_flag_ || (visible_ && textbox);
  draw_flag_ = false;
  return flag;
}

void InputDialog::onResize(const sf::Vector2f &size) {
  window_size_ = size;

  const float x = std::round((size.x - DIALOG_WIDTH_) / 2.f);
  const float y = std::round((size.y - dialog_height_) / 2.f);
  display_area_.setPosition({x, y});

  const float title_y = y + OUTER_PADDING_;
  title_text_.setPosition({x + OUTER_PADDING_, title_y});

  if (has_message_)
    message_text_.setPosition({x + OUTER_PADDING_, title_y + title_height_ + ROW_GAP_});

  const float input_x = x + OUTER_PADDING_;
  const float input_y = y + dialog_height_ - OUTER_PADDING_ - INPUT_HEIGHT_;
  input_bg_.setPosition({input_x, input_y});

  textbox_.setWidth(input_bg_.getSize().x - 2.f * utils::PADDING);
  textbox_.setPosition({input_x + utils::PADDING, input_y + 5.f});

  draw_flag_ = true;
}

} // namespace ui
