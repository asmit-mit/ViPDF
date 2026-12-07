#pragma once

#include <SFML/Graphics.hpp>

#include "pdf/pdf_renderer.h"
#include "ui/widget.h"

namespace ui {

struct VisualInfo {
  float zoom = 1.f;
  int rotate = 0;
};

struct PDFSearchResult {
  std::vector<fz_rect> local_rects;
  std::size_t start;
};

class PageView : public Widget {
public:
  PageView(
      const sf::Texture &dummy,
      const sf::Color selection_color,
      const sf::Color unselected_color,
      const sf::Color selected_color
  );

  void draw(sf::RenderTarget &window) const override;
  void update() override;

  sf::Sprite &getSprite();
  sf::RectangleShape &getReferenceShape();

  sf::Vector2f inverseTransformPos(const sf::Vector2f &pos) const;
  sf::Vector2f transformPos(const sf::Vector2f &pos) const;

  void move(const sf::Vector2f &delta);
  void setPosition(const sf::Vector2f &position);
  sf::Vector2f getPosition() const;
  sf::FloatRect getGlobalBounds() const;

  void setRotation(int rot);
  void setScale(const sf::Vector2f &size);
  sf::Vector2u getTextureSize() const;

  void setKey(const pdf::PdfRenderKey &key);
  pdf::PdfRenderKey getKey() const;

  void setTexture(std::shared_ptr<sf::Texture> texture);
  void reset(bool deep_reset = true);

  const PDFSearchResult &getSearchResults() const;
  sf::Vector2f getSearchResultPosition(std::size_t idx) const;

  void setSelectedSearchResult(std::size_t idx);
  void setSearchResults(PDFSearchResult search_results);
  void clearSearchResults();
  void showSearchResults();
  void hideSearchResults();

  void setSelections(const std::vector<fz_quad> *quads);
  void clearSelections();

  void setPageShapeSize(sf::Vector2f size);
  void syncPageShapePos();
  void syncPageShape();

  bool hasTexture() const;
  bool isInView(const sf::Vector2u &window_size) const;
  bool containsMouse(const sf::Vector2i &mouse_pos) const;

private:
  PDFSearchResult search_result_;
  sf::VertexArray search_boxes_{sf::PrimitiveType::Triangles};
  sf::VertexArray selection_boxes_{sf::PrimitiveType::Triangles};

  std::shared_ptr<sf::Texture> texture_;
  sf::RectangleShape original_shape_;
  sf::Sprite sprite_;
  pdf::PdfRenderKey key_;

  std::size_t selected_search_result_;

  bool active_{false};
  bool update_search_boxes_{false};
  bool show_search_results_{false};

  const sf::Color selection_color_;
  const sf::Color unselected_color_;
  const sf::Color selected_color_;
};

} // namespace ui
