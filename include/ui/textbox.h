#pragma once

#include "graphics/rich_text.h"
#include "ui/cursor.h"
#include "ui/widget.h"

namespace ui {

class Textbox : public Widget {
public:
  explicit Textbox(
      const graphics::FontLibrary &font_lib,
      graphics::GlyphAtlas &glyph_atlas,
      int char_size,
      const std::string &input_string
  );

  void draw(sf::RenderTarget &window) const override;
  void update() override;
  void handleEvent(const sf::Event &event) override;
  bool getAndConsumeDrawFlag() override;

  void setCursorSize(const sf::Vector2f &cursor_size);
  void setPosition(const sf::Vector2f &pos);
  sf::Vector2f getPosition() const;

  void show();
  void hide();
  void startEditing();
  void stopEditing();

  std::size_t size();
  void clear();
  void reset();

  void setText(const std::string &text);
  void setText(const std::u32string &text);
  const std::string &getText() const;
  const std::u32string &getTextU32() const;

  void setMask(bool enabled, char32_t mask_char = U'*');
  bool isMasked() const;

  void setTextColor(const sf::Color &color);
  void setHighlightColor(const sf::Color &color);
  void setHighlightTextColor(const sf::Color &color);

  void setWidth(float width);

  float getCursorX(std::size_t idx);
  void setCursorPosition(int pos);
  std::size_t getCursorPosition() const;

private:
  std::size_t findWordStart(std::size_t) const;
  std::size_t findWordEnd(std::size_t) const;

  void backspace();
  void del();
  void ctrlBackspace();
  void ctrlDel();
  void ctrlArrowRight();
  void ctrlArrowLeft();
  void selectAll();

  std::size_t getCharacterIndex(const sf::Vector2i &pos);
  std::size_t snapToCluster(std::size_t idx) const;
  void createSelectionBox();
  void rebuildDisplayTexts();

  void deleteSelection();
  void clearSelection();
  std::u32string getSelectedText() const;

  std::u32string displayString(const std::u32string &s) const;
  std::size_t prevIndex(std::size_t pos) const;
  std::size_t nextIndex(std::size_t pos) const;

  float getLocalX(std::size_t index) const;
  bool updateScroll();

private:
  struct Selection {
    std::size_t anchor = 0;
    std::size_t caret = 0;

    bool active() const {
      return anchor != caret;
    }

    std::size_t begin() const {
      return std::min(anchor, caret);
    }

    std::size_t end() const {
      return std::max(anchor, caret);
    }
  };

private:
  const graphics::FontLibrary &font_library_;
  sf::RectangleShape selection_box_;

  sf::Vector2f pos_{0.f, 0.f};
  sf::Vector2f cursor_size_{0.f, 0.f};

  ui::Cursor cursor_;
  bool cursor_dirty_{false};

  graphics::RichText display_text_;
  graphics::RichText display_text_selected_;

  std::string text_;
  std::u32string u32_text_;
  bool text_dirty_{false};

  bool masked_{false};
  char32_t mask_char_{U'*'};

  float width_{};
  float scroll_x_{};

  Selection selection_;
  bool selection_dirty_{false};
  bool selecting_{false};

  bool visible_{false};
  bool editing_{false};
};

} // namespace ui
