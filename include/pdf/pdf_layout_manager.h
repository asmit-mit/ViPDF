#pragma once

#include <SFML/Graphics.hpp>
#include <vector>

#include "core/render_scheduler.h"
#include "ui/page_view.h"

namespace pdf {

class PdfLayoutManager {
public:
  enum class Mode {
    Scrolling,
    SinglePage,
  };

public:
  PdfLayoutManager(core::RenderScheduler &scheduler, std::vector<ui::PageView> &pages);

  void setLayoutMode(Mode mode);
  void setAnchorPage(std::size_t idx);
  void setFrontPage(std::size_t idx);
  void setBackPage(std::size_t idx);

  Mode getLayoutMode() const;
  std::size_t getAnchorPage() const;
  std::size_t getFrontPage() const;
  std::size_t getBackPage() const;

  void setPageWithMaxWidth(std::size_t idx);
  void setWindowSize(sf::Vector2f window_size);
  void setPagePosDirty();

  void panCurrentPage(sf::Vector2f delta);
  void setInitialPagePos(const ui::VisualInfo &visual_state);
  void updatePagePositions(const ui::VisualInfo &visual_state);
  void updateAnchorPage(const ui::VisualInfo &visual_state);

  bool needInitialPos() const;
  bool isLayoutPending() const;
  bool anchorPageChanged() const;

  void reset();

private:
  void clampPageVertically(const ui::VisualInfo &visual_state);
  void clampPageHorizontally(const ui::VisualInfo &visual_state);
  void updateNeighbourPositions(const ui::VisualInfo &visual_state);
  void discretizePosition(ui::PageView &page);
  sf::Vector2f pageSize(std::size_t page_idx, const ui::VisualInfo &vs) const;

private:
  core::RenderScheduler &scheduler_;
  std::vector<ui::PageView> &pages_;

  std::size_t anchor_page_{};
  std::size_t front_page_{};
  std::size_t back_page_{};

  std::size_t page_with_max_width_{};

  bool page_positions_dirty_{false};
  bool scrolled_{false};
  bool window_size_changed_{false};

  bool need_initial_pos_{false};
  bool anchor_page_changed_;

  sf::Vector2f window_size_;
  sf::Vector2f old_window_size_;
  sf::Vector2f anchor_page_pos_before_scroll_{0.f, 0.f};

  Mode layout_mode_{Mode::Scrolling};

  static constexpr float GAP_{3.f};
  static constexpr float EPS_{1e-5f};
};

} // namespace pdf
