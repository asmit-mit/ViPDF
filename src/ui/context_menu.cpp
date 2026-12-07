#include "ui/context_menu.h"

#include "ui/ui_elements.h"
#include "utils/general.h"
#include <print>

namespace ui {

ContextMenu::ContextMenu(const sf::Font &font, core::EventBus &event_bus, const core::Config &config)
    : event_bus_(event_bus), copy_button_text_(font, "Copy", utils::TEXT_SIZE),
      highlight_button_text_(font, "H", utils::TEXT_SIZE),
      strikethrough_button_text_(font, "S", utils::TEXT_SIZE),
      underline_button_text_(font, "U", utils::TEXT_SIZE),
      remove_annot_button_text_(font, "Remove Annotation", utils::TEXT_SIZE) {
  background_.setFillColor(utils::hexToRGB(config.context_menu_background_color));
  background_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));
  background_.setOutlineThickness(-utils::OUTLINE_THICKNESS);

  separator_1_.setFillColor(utils::hexToRGB(config.context_menu_outline_color));
  separator_2_.setFillColor(utils::hexToRGB(config.context_menu_outline_color));
  separator_3_.setFillColor(utils::hexToRGB(config.context_menu_outline_color));

  menu_width_ = 2 * OUTER_PADDING_ + remove_annot_button_text_.getLocalBounds().size.x;
  separator_1_.setSize({menu_width_, SEPARATOR_HEIGHT_});
  separator_2_.setSize({menu_width_, SEPARATOR_HEIGHT_});
  separator_3_.setSize({menu_width_, SEPARATOR_HEIGHT_});

  copy_button_text_.setFillColor(utils::hexToRGB(config.context_menu_msg_text_color));
  remove_annot_button_text_.setFillColor(utils::hexToRGB(config.context_menu_msg_text_color));
  highlight_button_text_.setFillColor(utils::hexToRGB(config.context_menu_msg_text_color));
  strikethrough_button_text_.setFillColor(utils::hexToRGB(config.context_menu_msg_text_color));
  underline_button_text_.setFillColor(utils::hexToRGB(config.context_menu_msg_text_color));

  highlight_button_text_.setStyle(sf::Text::Style::Bold);
  strikethrough_button_text_.setStyle(sf::Text::Style::StrikeThrough);
  underline_button_text_.setStyle(sf::Text::Style::Underlined);

  hover_background_.setFillColor(utils::hexToRGB(config.context_menu_background_hover_color));
  marker_background_.setFillColor(utils::hexToRGB(config.context_menu_background_hover_color));

  annot_color_1_.setFillColor(utils::hexToRGB(config.highlight_color_1));
  annot_color_2_.setFillColor(utils::hexToRGB(config.highlight_color_2));
  annot_color_3_.setFillColor(utils::hexToRGB(config.highlight_color_3));
  annot_color_4_.setFillColor(utils::hexToRGB(config.highlight_color_4));
  annot_color_5_.setFillColor(utils::hexToRGB(config.highlight_color_5));

  annot_color_1_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));
  annot_color_2_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));
  annot_color_3_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));
  annot_color_4_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));
  annot_color_5_.setOutlineColor(utils::hexToRGB(config.context_menu_outline_color));

  annot_color_1_.setOutlineThickness(SEPARATOR_HEIGHT_);
  annot_color_2_.setOutlineThickness(SEPARATOR_HEIGHT_);
  annot_color_3_.setOutlineThickness(SEPARATOR_HEIGHT_);
  annot_color_4_.setOutlineThickness(SEPARATOR_HEIGHT_);
  annot_color_5_.setOutlineThickness(SEPARATOR_HEIGHT_);

  event_bus_.subscribe<
      const OpenPayload &>(core::Events::UI::OpenContextMenu, [this](const OpenPayload &p) {
    pos_ = {static_cast<float>(p.first.x), static_cast<float>(p.first.y)};
    context_type_ = p.second;
    layout();
    event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::ContextMenu);
    event_bus_.emit(core::Events::UI::SetCurosrType, ui::CursorType::Arrow);
  });

  event_bus_.subscribe<ui::UIElements>(core::Events::UI::SetFocus, [this](ui::UIElements focus) {
    const bool was_visible = visible_;
    visible_ = focus == ui::UIElements::ContextMenu;
    if (!visible_)
      resetPicks();
    if (visible_ != was_visible)
      draw_flag_ = true;
  });
}

void ContextMenu::handleEvent(const sf::Event &event) {
  if (!visible_)
    return;

  if (const auto *key = event.getIf<sf::Event::KeyPressed>()) {
    if (key->code == sf::Keyboard::Key::Escape)
      close();
    return;
  }

  if (const auto *moved = event.getIf<sf::Event::MouseMoved>()) {
    updateHover({static_cast<float>(moved->position.x), static_cast<float>(moved->position.y)});
    return;
  }

  if (const auto *pressed = event.getIf<sf::Event::MouseButtonPressed>()) {
    const sf::Vector2f
        mouse{static_cast<float>(pressed->position.x), static_cast<float>(pressed->position.y)};
    updateHover(mouse);

    if (pressed->button == sf::Mouse::Button::Left && hovered_ >= 0) {
      const Action action = buttons_[hovered_].action;

      if (isStyle(action) || isColor(action)) {
        (isStyle(action) ? picked_style_ : picked_color_) = action;
        marker_background_.setPosition(buttons_[hovered_].rect.position);
        marker_background_.setSize(buttons_[hovered_].rect.size);
        draw_flag_ = true;

        // apply only once both style and color are chosen
        if (picked_style_ && picked_color_) {
          const AnnotatePayload payload{context_type_, *picked_style_, *picked_color_};
          close();
          event_bus_.emit(core::Events::UI::ContextMenuAction, payload);
        }
        return; // otherwise stay open
      }

      // copy / remove actions close the menu
      close();
      event_bus_.emit(core::Events::UI::ContextMenuAction, action);
      return;
    }

    // clicking inside the menu but not on a button (padding, separator) keeps it open
    if (pressed->button == sf::Mouse::Button::Left && background_.getGlobalBounds().contains(mouse))
      return;

    // outside click or any right/middle click dismisses
    close();
  }
}

void ContextMenu::draw(sf::RenderTarget &window) const {
  if (!visible_)
    return;

  window.draw(background_);

  if (hovered_ >= 0)
    window.draw(hover_background_);

  for (const auto &b : buttons_) {
    if (b.action == picked_style_ || b.action == picked_color_)
      window.draw(marker_background_);
  }

  const bool has_copy = context_type_ == Context::Selection || context_type_ == Context::Image;
  const bool has_style = context_type_ == Context::Selection ||
                         context_type_ == Context::Annotation;

  if (has_copy)
    window.draw(copy_button_text_);

  if (has_style) {
    if (has_copy)
      window.draw(separator_1_);
    window.draw(highlight_button_text_);
    window.draw(strikethrough_button_text_);
    window.draw(underline_button_text_);
    window.draw(separator_2_);
    window.draw(annot_color_1_);
    window.draw(annot_color_2_);
    window.draw(annot_color_3_);
    window.draw(annot_color_4_);
    window.draw(annot_color_5_);
  }

  if (context_type_ == Context::Annotation) {
    window.draw(separator_3_);
    window.draw(remove_annot_button_text_);
  }
}

void ContextMenu::onResize(const sf::Vector2f &) {
  close();
}

void ContextMenu::resetPicks() {
  picked_style_.reset();
  picked_color_.reset();
}

void ContextMenu::close() {
  hovered_ = -1;
  resetPicks();
  draw_flag_ = true;
  event_bus_.emit(core::Events::UI::SetCurosrType, ui::CursorType::Arrow);
  event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::PdfView);
}

void ContextMenu::layout() {
  const float pad_x = OUTER_PADDING_;
  const float pad_y = OUTER_PADDING_ / 2.f;
  const float sep_gap = OUTER_PADDING_ / 4.f;
  const float inner_w = menu_width_ - 2.f * pad_x;

  background_.setPosition(pos_);
  buttons_.clear();
  hovered_ = -1;
  resetPicks();

  auto addButton = [&](Action a, float x, float y, float w, float h) {
    buttons_.push_back({a, sf::FloatRect({x, y}, {w, h})});
  };

  auto centerText = [](sf::Text &text, float x, float y, float w, float h) {
    const sf::FloatRect b = text.getLocalBounds();
    text.setPosition(
        {x + (w - b.size.x) / 2.f - b.position.x, y + (h - b.size.y) / 2.f - b.position.y}
    );
  };

  auto leftText = [&](sf::Text &text, float y, float h) {
    const sf::FloatRect b = text.getLocalBounds();
    text.setPosition({pos_.x + pad_x - b.position.x, y + (h - b.size.y) / 2.f - b.position.y});
  };

  auto placeSeparator = [&](sf::RectangleShape &sep, float &y) {
    y += sep_gap;
    sep.setPosition({pos_.x, y});
    y += SEPARATOR_HEIGHT_;
    y += sep_gap;
  };

  const bool has_copy = context_type_ == Context::Selection || context_type_ == Context::Image;
  const bool has_style = context_type_ == Context::Selection ||
                         context_type_ == Context::Annotation;
  const bool has_remove = context_type_ == Context::Annotation;

  float y = pos_.y + pad_y;

  // same button, but the action depends on what was right-clicked
  const Action copy_action = context_type_ == Context::Image
                                 ? Action::CopyImage
                                 : (context_type_ == Context::Annotation ? Action::CopyAnnotation
                                                                         : Action::CopySelection);
  if (has_copy) {
    leftText(copy_button_text_, y, SECTION_HEIGHT_);
    addButton(copy_action, pos_.x + pad_x / 2.f, y, inner_w + pad_x, SECTION_HEIGHT_);
    y += SECTION_HEIGHT_;
  }

  if (has_style) {
    placeSeparator(separator_1_, y);

    const float cell_w = inner_w / 3.f;
    sf::Text *texts[] =
        {&highlight_button_text_, &strikethrough_button_text_, &underline_button_text_};
    const Action acts[] = {Action::Highlight, Action::Strikethrough, Action::Underline};
    for (int i = 0; i < 3; ++i) {
      const float x = pos_.x + pad_x + i * cell_w;
      centerText(*texts[i], x, y, cell_w, SECTION_HEIGHT_);
      addButton(acts[i], x, y, cell_w, SECTION_HEIGHT_);
    }
    y += SECTION_HEIGHT_;

    placeSeparator(separator_2_, y);

    sf::RectangleShape *swatches[] =
        {&annot_color_1_, &annot_color_2_, &annot_color_3_, &annot_color_4_, &annot_color_5_};
    const Action color_acts[] =
        {Action::Color1, Action::Color2, Action::Color3, Action::Color4, Action::Color5};
    const float swatch = SECTION_HEIGHT_ - 10.f;
    const float cell = inner_w / 5.f;
    for (int i = 0; i < 5; ++i) {
      const float x = pos_.x + pad_x + i * cell;
      swatches[i]->setSize({swatch, swatch});
      swatches[i]->setPosition({x + (cell - swatch) / 2.f, y + (SECTION_HEIGHT_ - swatch) / 2.f});
      addButton(color_acts[i], x, y, cell, SECTION_HEIGHT_);
    }
    y += SECTION_HEIGHT_;
  }

  if (has_remove) {
    placeSeparator(separator_3_, y);
    leftText(remove_annot_button_text_, y, SECTION_HEIGHT_);
    addButton(Action::RemoveAnnotation, pos_.x + pad_x / 2.f, y, inner_w + pad_x, SECTION_HEIGHT_);
    y += SECTION_HEIGHT_;
  }

  y += pad_y;
  background_.setSize({menu_width_, y - pos_.y});
  draw_flag_ = true;
}

void ContextMenu::updateHover(const sf::Vector2f &mouse) {
  int found = -1;
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    if (buttons_[i].rect.contains(mouse)) {
      found = static_cast<int>(i);
      break;
    }
  }

  if (found == hovered_)
    return;

  hovered_ = found;
  if (hovered_ >= 0) {
    hover_background_.setPosition(buttons_[hovered_].rect.position);
    hover_background_.setSize(buttons_[hovered_].rect.size);
    event_bus_.emit(core::Events::UI::SetCurosrType, ui::CursorType::Hand);
  } else {
    event_bus_.emit(core::Events::UI::SetCurosrType, ui::CursorType::Arrow);
  }

  draw_flag_ = true;
}

} // namespace ui
