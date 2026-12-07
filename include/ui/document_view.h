#pragma once

#include <SFML/Graphics.hpp>

#include "core/bookmark_manager.h"
#include "core/config_reader.h"
#include "core/event_bus.h"
#include "core/global_marks.h"
#include "core/history_manager.h"
#include "core/input_handler.h"
#include "core/render_scheduler.h"
#include "mupdf/pdf/annot.h"
#include "pdf/pdf_document.h"
#include "pdf/pdf_layout_manager.h"
#include "pdf/pdf_search_controller.h"
#include "pdf/pdf_selection_controller.h"
#include "pdf/pdf_view_controller.h"
#include "ui/page_view.h"

namespace ui {

class DocumentView : public Widget {
public:
  explicit DocumentView(
      pdf::PdfDocument &document,
      core::HistoryManager &file_history,
      core::BookmarkManager &bookmark_manager,
      core::GlobalMarks &global_marks,
      core::RenderScheduler &scheduler,
      core::EventBus &event_bus,
      const core::Config &config
  );

  void draw(sf::RenderTarget &window) const override;
  void update() override;
  void handleEvent(const sf::Event &event) override;
  bool getAndConsumeDrawFlag() override;

  void onResize(const sf::Vector2f &size);
  void onOpenDocument(const std::string &filepath);

private:
  enum class Action {
    PanLeft,
    PanRight,
    PanUp,
    PanDown,
    HalfPageUp,
    HalfPageDown,
    PrevPage,
    NextPage,
    FirstPage,
    LastPage,
    ZoomIn,
    ZoomOut,
    FitPage,
    FitWidth,
    RotateCW,
    RotateCCW,
    Recolor,
    SearchNext,
    SearchPrev,
    CopySelection,
    AnnotateHighlight,
    AnnotateStrikethrough,
    AnnotateUnderline,
    AnnotateRemove,
    Cancel
  };

  enum class ScrollTo {
    LINK,
    SEARCH,
    BOOKMARK,
    RELOAD,
    PAN,
  };

  struct PageRange {
    int front;
    int back;

    bool contains(int i) const {
      return i >= front && i <= back;
    }

    int size() const {
      return back - front + 1;
    }
  };

  struct DrawState {
    std::size_t anchor{}, front{}, back{};
    pdf::PdfLayoutManager::Mode mode{pdf::PdfLayoutManager::Mode::Scrolling};
    bool need_initial_pos{false}, layout_pending{false};
    bool operator==(const DrawState &) const = default;
  };

private:
  void onCloseDocument();
  void onSwitchPage(int page_idx);
  void onSearchPage(const std::u32string &text);
  void onAnnotate(std::vector<std::size_t> pages);
  void onAuthenticate();

  void registerEvents();
  void registerKeybindings();
  bool canWorkWithDocument() const;

  float getAnchorPageHeight() const;
  sf::Vector2f getSearchResultPos(std::size_t anchor_page) const;
  sf::Vector2f getPageOffsetFromCenter(std::size_t page_idx) const;

  void renderRequestedPages();
  void requestVisiblePages(std::size_t page_idx, float zoom, int rotate, bool recolor);
  PageRange computeVisibleRange(std::size_t anchor, float zoom, int rotate) const;
  PageRange computeRetainedRange(PageRange visible) const;
  void
  releaseOutOfWindowPages(PageRange visible, PageRange retained, const pdf::PdfRenderKey &target);

  void addScrollImpulse(sf::Vector2f impulse);
  void applyScrollMomentum();

  void resetView();

  void execute(const core::InputCmd<Action> &cmd);
  void handleScroll(const sf::Event::MouseWheelScrolled &scroll);
  void panBy(sf::Vector2f delta);
  void zoomBy(float delta);
  void fitPage();
  void fitWidth();
  void gotoPage(std::optional<std::size_t> one_based, std::size_t fallback);
  void stepSearch(bool forward);
  void copySelection();
  void addAnnotation(enum pdf_annot_type type, int color_index);
  void removeAnnotation();
  void emitSearchState(bool show);

  bool isPageSwitchAction(Action action);

private:
  std::vector<PageView> pages_;
  pdf::PdfDocument &document_;
  pdf::PdfLayoutManager layout_manager_;
  pdf::PdfViewController view_controller_;
  pdf::PdfSearchController search_controller_;
  pdf::PdfSelectionController selection_controller_;

  const core::Config &config_;
  core::EventBus &event_bus_;
  core::HistoryManager &file_history_;
  core::BookmarkManager &bookmark_manager_;
  core::GlobalMarks &global_marks_;
  core::RenderScheduler &scheduler_;
  core::InputHandler<Action> input_handler_;

  sf::Texture dummy_;

  DrawState last_draw_state_;
  bool last_can_work_{false};

  bool focus_update_{false};
  bool should_take_input_{false};
  bool update_recolor_{false};
  bool recolor_;
  bool selecting_{false};

  sf::Vector2f window_size_;
  sf::Clock page_switch_clock_;
  static constexpr sf::Time PAGE_SWITCH_DELAY_{sf::milliseconds(20)};

  const sf::Color selection_box_color_;
  const sf::Color search_box_color_;
  const sf::Color selected_search_box_color_;

  const std::array<sf::Color, 5> annot_colors_;

  std::optional<int> pending_page_swtich_;
  std::optional<sf::Vector2f> pending_page_scroll_;
  std::optional<float> pending_zoom_update_;
  std::optional<int> pending_rotate_update_;
  std::optional<PageRange> kept_range_;

  sf::Vector2i last_right_click_pos_{};
  std::size_t last_right_click_page_{};

  ScrollTo scroll_to_;
  sf::Vector2f scroll_velocity_{0.f, 0.f};
  sf::Clock momentum_clock_;
  static constexpr float MOMENTUM_GAIN_{2.f};
  static constexpr float MOMENTUM_FRICTION_{8.f};
  static constexpr float MOMENTUM_MIN_SPEED_{10.f};

  static constexpr int PREFETCH_COUNT_{2};
};

} // namespace ui
