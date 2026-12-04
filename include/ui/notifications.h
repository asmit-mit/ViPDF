#pragma once

#include "core/config_reader.h"
#include "core/event_bus.h"
#include "graphics/rich_text.h"
#include "ui/widget.h"

namespace ui {

class Notifications : public Widget {
public:
  explicit Notifications(
      const graphics::FontLibrary &font_lib,
      graphics::GlyphAtlas &glyph_atlas,
      const sf::Font &font_normal,
      const sf::Font &font_bold,
      core::EventBus &event_bus,
      const core::Config &config
  );

  void draw(sf::RenderTarget &window) const override;
  void update() override;
  void handleEvent(const sf::Event &event) override;

  void onResize(const sf::Vector2f &size);

private:
  void show(const std::string &msg);
  void applyMessage(const std::string &msg);
  void layout();
  std::string
  wrapText(const std::string &raw, const sf::Font &font, unsigned int char_size, float max_width);

private:
  core::EventBus &event_bus_;
  const graphics::FontLibrary &font_library_;
  const sf::Font &font_normal_;
  const sf::Font &font_bold_;

  sf::Text display_header_;
  std::string pending_msg_;
  graphics::RichText display_msg_;
  sf::RectangleShape display_area_;
  sf::Clock display_timer_;
  sf::Clock blink_timer_;
  sf::Vector2f window_size_;

  sf::Color idle_color_;
  sf::Color hover_color_;

  bool visible_{false};
  bool hovered_{false};
  bool blinking_{false};

  static constexpr float MAX_WIDTH_{400.f};
  static constexpr float PADDING_{10.f};
  static constexpr float TIMEOUT_{5.f};
  static constexpr sf::Time BLINK_DURATION_{sf::milliseconds(120)};
};

} // namespace ui
