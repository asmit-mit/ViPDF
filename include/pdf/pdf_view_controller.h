#pragma once

#include <vector>

#include "core/render_scheduler.h"
#include "ui/page_view.h"

namespace pdf {

class PdfViewController {
public:
  PdfViewController(core::RenderScheduler &scheduler, std::vector<ui::PageView> &pages);

  void setZoom(float zoom, bool wait = true);
  void setRotate(int rotate, bool wait = true);
  void setSyncDirty();

  void clearPendingUpdates();
  void clearSyncDirty();

  void setWindowSize(sf::Vector2f window_size);

  float getZoom() const;
  int getRotate() const;
  ui::VisualInfo getState() const;

  bool isSyncDirty() const;
  bool isUpdatePending() const;
  bool canUpdatePages() const;

  void syncWithTargetState(std::size_t front, std::size_t anchor, std::size_t back);

  void reset();

private:
  core::RenderScheduler &scheduler_;
  std::vector<ui::PageView> &pages_;

  ui::VisualInfo target_state_;

  sf::Clock scale_rot_update_timer_;
  sf::Vector2f window_size_;

  bool pending_page_update_{false};
  bool sync_state_dirty_{false};

  static constexpr sf::Time SCALE_ROT_DEBOUNCE_MS_{sf::milliseconds(200)};
  static constexpr float MIN_ZOOM_{0.2f};
  static constexpr float MAX_ZOOM_{5.f};
};

} // namespace pdf
