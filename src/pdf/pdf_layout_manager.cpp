#include "pdf/pdf_layout_manager.h"

#include "ui/page_view.h"
#include "utils/constants.h"

namespace pdf {

PdfLayoutManager::PdfLayoutManager(
    core::RenderScheduler &scheduler, std::vector<ui::PageView> &pages
)
    : scheduler_(scheduler), pages_(pages) {
}

void PdfLayoutManager::setLayoutMode(Mode mode) {
  layout_mode_ = mode;
  page_positions_dirty_ = true;
}

void PdfLayoutManager::setAnchorPage(std::size_t idx) {
  anchor_page_ = idx;
  need_initial_pos_ = true;
  page_positions_dirty_ = true;
  scrolled_ = false;
}

void PdfLayoutManager::setFrontPage(std::size_t idx) {
  front_page_ = idx;
}

void PdfLayoutManager::setBackPage(std::size_t idx) {
  back_page_ = idx;
}

PdfLayoutManager::Mode PdfLayoutManager::getLayoutMode() const {
  return layout_mode_;
}

std::size_t PdfLayoutManager::getAnchorPage() const {
  return anchor_page_;
}

std::size_t PdfLayoutManager::getFrontPage() const {
  return front_page_;
}

std::size_t PdfLayoutManager::getBackPage() const {
  return back_page_;
}

void PdfLayoutManager::setPageWithMaxWidth(std::size_t idx) {
  page_with_max_width_ = idx;
}

void PdfLayoutManager::setWindowSize(sf::Vector2f window_size) {
  old_window_size_ = window_size_;
  window_size_ = window_size;
  page_positions_dirty_ = true;
  window_size_changed_ = true;
}

void PdfLayoutManager::setPagePosDirty() {
  page_positions_dirty_ = true;
}

void PdfLayoutManager::panCurrentPage(sf::Vector2f delta) {
  if (std::abs(delta.y) >= EPS_) {
    anchor_page_pos_before_scroll_ = pages_[anchor_page_].getPosition();
    scrolled_ = true;
  }

  pages_[anchor_page_].move(delta);
  page_positions_dirty_ = true;
}

void PdfLayoutManager::setInitialPagePos(const ui::VisualInfo &visual_state) {
  if (pages_.empty())
    return;

  auto &curr = pages_[anchor_page_];

  if (window_size_changed_) {
    const sf::Vector2f new_center{window_size_.x * 0.5f, window_size_.y * 0.5f};
    const sf::Vector2f curr_size = pageSize(anchor_page_, visual_state);

    if (curr_size.x <= window_size_.x) {
      curr.setPosition({new_center.x, curr.getPosition().y});
    } else {
      const sf::Vector2f old_center{old_window_size_.x * 0.5f, old_window_size_.y * 0.5f};
      const auto local_focus = curr.getSprite().getInverseTransform().transformPoint(old_center);
      const auto focus_after = curr.getSprite().getTransform().transformPoint(local_focus);
      curr.move(new_center - focus_after);
    }

    window_size_changed_ = false;
    page_positions_dirty_ = true;
  }

  if (need_initial_pos_) {
    const auto size = pageSize(anchor_page_, visual_state);
    const float limit = window_size_.y - utils::CMDLINE_HEIGHT;

    float x = window_size_.x * 0.5f;
    float y = size.y <= limit ? limit * 0.5f : size.y * 0.5f;
    curr.setPosition({x, y});

    need_initial_pos_ = false;
    page_positions_dirty_ = true;
  }
}

void PdfLayoutManager::updatePagePositions(const ui::VisualInfo &visual_state) {
  if (!page_positions_dirty_)
    return;

  ui::PageView &curr = pages_[anchor_page_];

  clampPageVertically(visual_state);
  clampPageHorizontally(visual_state);
  discretizePosition(curr);

  if (layout_mode_ == Mode::SinglePage) {
    page_positions_dirty_ = false;
    return;
  }

  updateNeighbourPositions(visual_state);

  const sf::Vector2f front_size = pageSize(front_page_, visual_state);
  const sf::Vector2f back_size = pageSize(back_page_, visual_state);

  const float front_top = pages_[front_page_].getPosition().y - front_size.y * 0.5f;
  const float back_bottom = pages_[back_page_].getPosition().y + back_size.y * 0.5f;
  const float bottom_limit = window_size_.y - utils::CMDLINE_HEIGHT;
  const float curr_y = curr.getPosition().y;
  const float total_height = back_bottom - front_top;

  const bool at_top = front_page_ == 0;
  const bool at_bottom = back_page_ + 1 >= pages_.size();

  if (at_top && at_bottom && total_height < bottom_limit) {
    const float offset = (bottom_limit * 0.5f) - (front_top + total_height * 0.5f);
    curr.setPosition({curr.getPosition().x, curr_y + offset});
  } else if (at_top && front_top > 0.f) {
    curr.setPosition({curr.getPosition().x, curr_y - front_top});
  } else if (at_bottom && back_bottom < bottom_limit) {
    curr.setPosition({curr.getPosition().x, curr_y + (bottom_limit - back_bottom)});
  }

  discretizePosition(curr);
  updateNeighbourPositions(visual_state);

  page_positions_dirty_ = false;
}

void PdfLayoutManager::updateAnchorPage(const ui::VisualInfo &visual_state) {
  anchor_page_changed_ = false;

  if (need_initial_pos_ || layout_mode_ == Mode::SinglePage || pages_.empty())
    return;

  if (!scrolled_)
    return;
  scrolled_ = false;

  const float center_y = window_size_.y * 0.5f;

  std::size_t idx = anchor_page_;
  float y = pages_[anchor_page_].getPosition().y;
  float dist = std::abs(y - center_y);
  float h = pageSize(idx, visual_state).y;

  if (y < center_y) {
    while (idx + 1 < pages_.size()) {
      const float next_h = pageSize(idx + 1, visual_state).y;
      const float next_y = y + h * 0.5f + GAP_ + next_h * 0.5f;
      const float next_dist = std::abs(next_y - center_y);
      if (next_dist >= dist)
        break;

      ++idx;
      y = next_y;
      h = next_h;
      dist = next_dist;
    }
  } else {
    while (idx > 0) {
      const float prev_h = pageSize(idx - 1, visual_state).y;
      const float prev_y = y - h * 0.5f - GAP_ - prev_h * 0.5f;
      const float prev_dist = std::abs(prev_y - center_y);
      if (prev_dist >= dist)
        break;

      --idx;
      y = prev_y;
      h = prev_h;
      dist = prev_dist;
    }
  }

  if (idx == anchor_page_)
    return;

  const float x = pages_[anchor_page_].getPosition().x;
  pages_[idx].setPosition({x, y});

  anchor_page_ = idx;
  anchor_page_changed_ = true;
  page_positions_dirty_ = true;
}

bool PdfLayoutManager::needInitialPos() const {
  return need_initial_pos_;
}

bool PdfLayoutManager::isLayoutPending() const {
  return need_initial_pos_ || page_positions_dirty_;
}

bool PdfLayoutManager::anchorPageChanged() const {
  return anchor_page_changed_;
}

void PdfLayoutManager::clampPageVertically(const ui::VisualInfo &visual_state) {
  const bool single_page = layout_mode_ == Mode::SinglePage;
  const bool is_first = single_page || anchor_page_ == 0;
  const bool is_last = single_page || anchor_page_ + 1 >= pages_.size();

  if (!is_first && !is_last)
    return;

  auto &page = pages_[anchor_page_];
  const float h = pageSize(anchor_page_, visual_state).y;
  const float y = page.getPosition().y;
  const float top = y - h * 0.5f;
  const float bottom = y + h * 0.5f;
  const float limit = window_size_.y - utils::CMDLINE_HEIGHT;

  float dy = 0.f;
  if (is_first && is_last && h < limit)
    dy = limit * 0.5f - y;
  else if (is_first && top > 0.f)
    dy = -top;
  else if (is_last && bottom < limit)
    dy = limit - bottom;

  if (dy != 0.f)
    page.setPosition({page.getPosition().x, y + dy});
}

void PdfLayoutManager::clampPageHorizontally(const ui::VisualInfo &visual_state) {
  auto &page = pages_[anchor_page_];
  const auto key =
      pdf::PdfRenderKey{page_with_max_width_, visual_state.zoom, visual_state.rotate, 0};

  const float window_w = window_size_.x;
  const float page_w = static_cast<float>(scheduler_.getPageSize(key).x);
  const float half_w = page_w * 0.5f;

  sf::Vector2f pos = page.getPosition();

  if (page_w <= window_w) {
    pos.x = window_w * 0.5f;
  } else {
    const float min_x = window_w - half_w;
    const float max_x = half_w;
    pos.x = std::clamp(pos.x, min_x, max_x);
  }

  page.setPosition(pos);
}

void PdfLayoutManager::updateNeighbourPositions(const ui::VisualInfo &visual_state) {
  if (anchor_page_ > front_page_) {
    sf::Vector2f below_size = pageSize(anchor_page_, visual_state);
    for (int i = static_cast<int>(anchor_page_) - 1; i >= static_cast<int>(front_page_); --i) {
      const auto below_pos = pages_[i + 1].getPosition();
      const sf::Vector2f curr_size = pageSize(i, visual_state);

      pages_[i].setPosition(
          {below_pos.x, below_pos.y - below_size.y * 0.5f - GAP_ - curr_size.y * 0.5f}
      );
      below_size = curr_size;
    }
  }

  if (anchor_page_ < back_page_) {
    sf::Vector2f above_size = pageSize(anchor_page_, visual_state);
    for (std::size_t i = anchor_page_ + 1; i <= back_page_; ++i) {
      const auto above_pos = pages_[i - 1].getPosition();
      const sf::Vector2f curr_size = pageSize(i, visual_state);

      pages_[i].setPosition(
          {above_pos.x, above_pos.y + above_size.y * 0.5f + GAP_ + curr_size.y * 0.5f}
      );
      above_size = curr_size;
    }
  }
}

void PdfLayoutManager::discretizePosition(ui::PageView &page) {
  const auto &loc = page.getPosition();
  page.setPosition({0.f, 0.f});
  const sf::Vector2f offset = page.getSprite().getTransform().transformPoint({0.f, 0.f});

  const float x = std::round(loc.x + offset.x) - offset.x;
  const float y = std::round(loc.y + offset.y) - offset.y;
  page.setPosition({x, y});
}

sf::Vector2f PdfLayoutManager::pageSize(std::size_t page_idx, const ui::VisualInfo &vs) const {
  const auto key = pdf::PdfRenderKey{page_idx, vs.zoom, vs.rotate, 0};
  const auto s = scheduler_.getPageSize(key);
  return {static_cast<float>(s.x), static_cast<float>(s.y)};
}

void PdfLayoutManager::reset() {
  page_with_max_width_ = 0;
  front_page_ = 0;
  anchor_page_ = 0;
  back_page_ = 0;
  page_positions_dirty_ = false;
  anchor_page_pos_before_scroll_ = {0.f, 0.f};
  anchor_page_changed_ = false;
  need_initial_pos_ = false;
  scrolled_ = false;
}

} // namespace pdf
