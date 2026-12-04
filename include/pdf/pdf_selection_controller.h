#pragma once

#include <vector>

#include "pdf/pdf_document.h"
#include "ui/page_view.h"

namespace pdf {

class PDFSelectionController {
public:
  PDFSelectionController(PDFDocument &document, std::vector<ui::PageView> &pages);

  bool isSelectionDirty() const;
  bool isSelectionEmpty() const;

  void setSelectedImage(fz_image *img);
  fz_image *getSelectedImage() const;
  void setSelectionStart(std::size_t page_idx, const sf::Vector2i &screen_pos);
  void setSelectionEnd(std::size_t page_idx, const sf::Vector2i &screen_pos);
  std::pair<std::size_t, sf::Vector2f> getSelectionStart() const;
  std::pair<std::size_t, sf::Vector2f> getSelectionEnd() const;

  void createSelection();

  std::string copySelection();

  void showSelection();
  bool isShowingSelection() const;

  void reset();

private:
  static constexpr std::size_t kNone = static_cast<std::size_t>(-1);
  std::vector<ui::PageView> &pages_;
  PDFDocument &document_;

  bool selection_visible_{false};
  bool selection_dirty_{false};
  std::size_t start_page_{kNone};
  std::size_t end_page_{kNone};
  sf::Vector2f start_point_{0.f, 0.f};
  sf::Vector2f end_point_{0.f, 0.f};
  fz_image *selected_image_{nullptr};
};

} // namespace pdf
