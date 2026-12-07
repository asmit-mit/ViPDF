#include "ui/document_view.h"

#include <algorithm>
#include <clip.h>
#include <cmath>
#include <mupdf/pdf/annot.h>
#include <stdexcept>
#include <utf8.h>

#include "core/global_marks.h"
#include "core/input_handler.h"
#include "pdf/pdf_layout_manager.h"
#include "pdf/pdf_renderer.h"
#include "pdf/pdf_selection_controller.h"
#include "ui/context_menu.h"
#include "ui/ui_elements.h"
#include "utils/constants.h"
#include "utils/filesystem.h"
#include "utils/general.h"
#include "utils/render.h"

namespace ui {

DocumentView::DocumentView(
    pdf::PdfDocument &document,
    core::HistoryManager &file_history,
    core::BookmarkManager &bookmark_manager,
    core::GlobalMarks &global_marks,
    core::RenderScheduler &scheduler,
    core::EventBus &event_bus,
    const core::Config &config
)
    : document_(document), layout_manager_(scheduler, pages_), view_controller_(scheduler, pages_),
      search_controller_(pages_), selection_controller_(document_, pages_), config_(config),
      event_bus_(event_bus), file_history_(file_history), bookmark_manager_(bookmark_manager),
      global_marks_(global_marks), scheduler_(scheduler),
      selection_box_color_(utils::hexToRGBA(config.selection_highlight_color)),
      search_box_color_(utils::hexToRGBA(config.search_box_color)),
      selected_search_box_color_(utils::hexToRGBA(config.search_highlight_color)),
      annot_colors_({
          utils::hexToRGB(config_.highlight_color_1),
          utils::hexToRGB(config_.highlight_color_2),
          utils::hexToRGB(config_.highlight_color_3),
          utils::hexToRGB(config_.highlight_color_4),
          utils::hexToRGB(config_.highlight_color_5),
      }) {
  recolor_ = config_.default_recolor;
  registerKeybindings();
  registerEvents();
}

void DocumentView::draw(sf::RenderTarget &window) const {
  if (!canWorkWithDocument())
    return;

  pages_[layout_manager_.getAnchorPage()].draw(window);

  if (layout_manager_.getLayoutMode() == pdf::PdfLayoutManager::Mode::SinglePage)
    return;

  for (std::size_t i = layout_manager_.getFrontPage(); i <= layout_manager_.getBackPage(); i++) {
    if (i != layout_manager_.getAnchorPage())
      pages_[i].draw(window);
  }
}

void DocumentView::update() {
  const bool can_work = canWorkWithDocument();
  if (can_work != last_can_work_) {
    last_can_work_ = can_work;
    draw_flag_ = true;
  }
  if (!can_work)
    return;

  // pending updates
  if (pending_zoom_update_) {
    view_controller_.setZoom(*pending_zoom_update_, false);
    pending_zoom_update_.reset();
  }

  if (pending_rotate_update_) {
    view_controller_.setRotate(*pending_rotate_update_, false);
    pending_rotate_update_.reset();
  }

  if (pending_page_swtich_) {
    onSwitchPage(*pending_page_swtich_);
    pending_page_swtich_.reset();
  }

  std::size_t front_page = layout_manager_.getFrontPage();
  std::size_t anchor_page = layout_manager_.getAnchorPage();
  std::size_t back_page = layout_manager_.getBackPage();
  const VisualInfo view_state = view_controller_.getState();

  // instantly update colors
  if (update_recolor_) {
    recolor_ = !recolor_;
    requestVisiblePages(layout_manager_.getAnchorPage(), view_state.zoom, view_state.rotate, recolor_);
    update_recolor_ = false;
  }

  // make new selections
  if (selection_controller_.isSelectionDirty())
    selection_controller_.createSelection();

  // update zoom and rotation if timer up
  if (view_controller_.canUpdatePages()) {
    requestVisiblePages(layout_manager_.getAnchorPage(), view_state.zoom, view_state.rotate, recolor_);
    event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);
    view_controller_.clearPendingUpdates();
  }

  // render requested pages
  renderRequestedPages();

  // visually change page sprite shapEncrypt and protect PDF with a passwe and size via setScale and
  // setRotate before requesting for page texture with higher resolution and equivalent scale and
  // rotation until timer runs out
  if (view_controller_.isSyncDirty()) {
    view_controller_.syncWithTargetState(front_page, anchor_page, back_page);
    layout_manager_.setPagePosDirty();
  }

  // set base positions for anchor pages and neighbors
  // (after page switching, or window size change)
  layout_manager_.setInitialPagePos(view_state);

  // apply momentum on scrolling
  applyScrollMomentum();

  // request for page panning for new search result focus
  if (search_controller_.isSearchPosDirty()) {
    pending_page_scroll_ = getSearchResultPos(*search_controller_.getSelectedPage());
    scroll_to_ = ScrollTo::SEARCH;
    search_controller_.clearSearchPosDirty();
  }

  // pan pages and update neighbors *only after base anchor position is set*
  if (pending_page_scroll_ && pages_[anchor_page].hasTexture() &&
      !layout_manager_.needInitialPos()) {
    pages_[anchor_page].syncPageShapePos();
    pages_[anchor_page].syncPageShape();

    switch (scroll_to_) {
    case ScrollTo::RELOAD:
    case ScrollTo::BOOKMARK:
    case ScrollTo::LINK:
      layout_manager_.panCurrentPage(-pages_[anchor_page].transformPos(*pending_page_scroll_));
      break;
    case ScrollTo::SEARCH:
      layout_manager_.panCurrentPage(
          window_size_ * 0.5f - pages_[anchor_page].transformPos(*pending_page_scroll_)
      );
      break;
    case ScrollTo::PAN:
      layout_manager_.panCurrentPage(*pending_page_scroll_);
      break;
    default:
      break;
    }
    pending_page_scroll_.reset();
  }

  // update all pages after initial page setup
  // (clamp, neighbor page positions etc...)
  layout_manager_.updatePagePositions(view_state);

  // update anchor page and request for
  // new pages if anchor page is changed due to scrolling
  layout_manager_.updateAnchorPage(view_state);
  anchor_page = layout_manager_.getAnchorPage();
  if (layout_manager_.anchorPageChanged()) {
    requestVisiblePages(anchor_page, view_state.zoom, view_state.rotate, recolor_);
    event_bus_
        .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(anchor_page + 1, document_.pageCount()));
  }

  front_page = layout_manager_.getFrontPage();
  back_page = layout_manager_.getBackPage();

  // update shape and position of anchor page sprits's reference shape
  for (std::size_t i = front_page; i <= back_page; i++) {
    pages_[i].syncPageShapePos();
    pages_[i].syncPageShape();
  }

  for (std::size_t i = front_page; i <= back_page; i++)
    pages_[i].update();

  const DrawState now{
      layout_manager_.getAnchorPage(),
      layout_manager_.getFrontPage(),
      layout_manager_.getBackPage(),
      layout_manager_.getLayoutMode(),
      layout_manager_.needInitialPos(),
      layout_manager_.isLayoutPending(),
  };
  if (!(now == last_draw_state_)) {
    last_draw_state_ = now;
    draw_flag_ = true;
  }

  if (focus_update_ && !should_take_input_) {
    input_handler_.reset();
    event_bus_.emit(core::Events::UI::SetPendingKeys, std::string(""));
    focus_update_ = false;
  }
}

void DocumentView::handleEvent(const sf::Event &event) {
  if (!canWorkWithDocument() || !should_take_input_)
    return;

  const std::size_t front_page = layout_manager_.getFrontPage();
  const std::size_t back_page = layout_manager_.getBackPage();

  if (should_take_input_) {
    if (const auto cmd = input_handler_.handleEvent(event)) {
      if (!isPageSwitchAction(cmd->action)) {
        execute(*cmd);
      } else if (page_switch_clock_.getElapsedTime() >= PAGE_SWITCH_DELAY_) {
        page_switch_clock_.restart();
        execute(*cmd);
      }
    }

    if (event.is<sf::Event::KeyPressed>())
      event_bus_.emit(core::Events::UI::SetPendingKeys, input_handler_.pendingText());

    if (const auto *scroll = event.getIf<sf::Event::MouseWheelScrolled>())
      handleScroll(*scroll);
  }

  if (const auto *mouse = event.getIf<sf::Event::MouseButtonPressed>()) {
    if (mouse->button == sf::Mouse::Button::Right) {
      for (std::size_t i = front_page; i <= back_page; i++) {
        document_.loadPageContent(i);
        if (!pages_[i].containsMouse(mouse->position))
          continue;

        const auto point = pages_[i].inverseTransformPos(sf::Vector2f(mouse->position));
        const auto img = document_.getPage(i).mouseInImage(point);

        if (img) {
          event_bus_
              .emit(core::Events::UI::OpenContextMenu, std::make_pair(mouse->position, ContextMenu::Context::Image));
          selection_controller_.setSelectedImage(img);
        } else if (document_.getPage(i).mouseInSelection(point))
          event_bus_
              .emit(core::Events::UI::OpenContextMenu, std::make_pair(mouse->position, ContextMenu::Context::Selection));
        else if (document_.mouseInAnnotation(i, point))
          event_bus_
              .emit(core::Events::UI::OpenContextMenu, std::make_pair(mouse->position, ContextMenu::Context::Annotation));

        last_right_click_pos_ = mouse->position;
        last_right_click_page_ = i;
        break;
      }

      return;
    }

    if (selection_controller_.isShowingSelection())
      selection_controller_.reset();
    selecting_ = true;

    for (std::size_t i = front_page; i <= back_page; i++) {
      if (pages_[i].containsMouse(mouse->position)) {
        selection_controller_.setSelectionStart(i, mouse->position);
        break;
      }
    }

    selection_controller_.showSelection();
  }

  if (const auto *move = event.getIf<sf::Event::MouseMoved>()) {
    auto cursor = ui::CursorType::Arrow;
    for (std::size_t i = front_page; i <= back_page; i++) {
      document_.loadPageContent(i);

      if (!pages_[i].containsMouse(move->position))
        continue;

      if (selecting_)
        selection_controller_.setSelectionEnd(i, move->position);

      const auto point = pages_[i].inverseTransformPos(sf::Vector2f(move->position));

      if (document_.getPage(i).mouseInLink(point))
        cursor = ui::CursorType::Hand;
      else if (document_.getPage(i).mouseInText(point))
        cursor = ui::CursorType::Text;

      break;
    }

    if (should_take_input_)
      event_bus_.emit(core::Events::UI::SetCurosrType, cursor);
  }

  if (const auto *_ = event.getIf<sf::Event::MouseButtonReleased>()) {
    const auto location = selection_controller_.getSelectionStart();

    if (selection_controller_.singlePointClick()) {
      const auto link = document_.getPage(location.first).mouseInLink(location.second);
      const auto img = document_.getPage(location.first).mouseInImage(location.second);

      if (link) {
        if (link->type == pdf::PdfLinkType::INTERNAL) {
          pending_page_swtich_ = link->target_page;
          if (!std::isnan(link->x) && !std::isnan(link->y)) {
            pending_page_scroll_ = {link->x, link->y};
            scroll_to_ = ScrollTo::LINK;
          }
        } else {
          event_bus_.emit(core::Events::Dialog::OpenExternalLink, link->url);
          event_bus_.emit(core::Events::UI::SetCurosrType, CursorType::Arrow);
          event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::ExternalLinkDialog);
        }
      }

      if (img) {
        selection_controller_.setSelectedImage(img);
        event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("Image has been selected"));
      }
    }

    selecting_ = false;
  }
}

bool DocumentView::getAndConsumeDrawFlag() {
  bool flag = draw_flag_;
  draw_flag_ = false;

  if (pages_.empty())
    return flag;

  const std::size_t front = layout_manager_.getFrontPage();
  const std::size_t back = std::min(layout_manager_.getBackPage(), pages_.size() - 1);

  for (std::size_t i = front; i <= back; ++i)
    flag |= pages_[i].getAndConsumeDrawFlag();

  return flag;
}

void DocumentView::handleScroll(const sf::Event::MouseWheelScrolled &scroll) {
  const float impulse = scroll.delta * 40.f * MOMENTUM_FRICTION_ * MOMENTUM_GAIN_;

  if (scroll.wheel == sf::Mouse::Wheel::Vertical) {
    if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
        sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RControl))
      zoomBy(scroll.delta * config_.delta_zoom);
    else
      addScrollImpulse({0.f, impulse});
  } else if (scroll.wheel == sf::Mouse::Wheel::Horizontal) {
    addScrollImpulse({impulse, 0.f});
  }
}

void DocumentView::execute(const core::InputCmd<Action> &cmd) {
  const std::size_t times = cmd.countOr(1);
  const float n = static_cast<float>(times);
  const std::size_t anchor_page = layout_manager_.getAnchorPage();
  const std::size_t last_page = document_.pageCount() - 1;
  const auto rotate = view_controller_.getState().rotate;
  const float scroll_dist = config_.delta_scroll * window_size_.y;

  switch (cmd.action) {
  case Action::PanLeft:
    panBy({scroll_dist * n, 0.f});
    break;
  case Action::PanRight:
    panBy({-scroll_dist * n, 0.f});
    break;
  case Action::PanUp:
    panBy({0.f, scroll_dist * n});
    break;
  case Action::PanDown:
    panBy({0.f, -scroll_dist * n});
    break;
  case Action::HalfPageUp:
    panBy({0.f, getAnchorPageHeight() * 0.5f * n});
    break;
  case Action::HalfPageDown:
    panBy({0.f, -getAnchorPageHeight() * 0.5f * n});
    break;

  case Action::PrevPage:
    pending_page_swtich_ = anchor_page > times ? anchor_page - times : 0;
    break;
  case Action::NextPage:
    pending_page_swtich_ = std::min(last_page, anchor_page + times);
    break;
  case Action::FirstPage:
    gotoPage(cmd.count, 0);
    break;
  case Action::LastPage:
    gotoPage(cmd.count, last_page);
    break;

  case Action::ZoomIn:
    zoomBy(config_.delta_zoom);
    break;
  case Action::ZoomOut:
    zoomBy(-config_.delta_zoom);
    break;
  case Action::FitPage:
    fitPage();
    break;
  case Action::FitWidth:
    fitWidth();
    break;

  case Action::RotateCW:
    view_controller_.setRotate((rotate + 1) % 4);
    break;
  case Action::RotateCCW:
    view_controller_.setRotate((rotate + 3) % 4);
    break;
  case Action::Recolor:
    update_recolor_ = true;
    break;

  case Action::SearchNext:
    stepSearch(true);
    break;
  case Action::SearchPrev:
    stepSearch(false);
    break;

  case Action::CopySelection:
    copySelection();
    break;

  case Action::AnnotateHighlight:
    if (cmd.arg)
      addAnnotation(PDF_ANNOT_HIGHLIGHT, *cmd.arg);
    break;
  case Action::AnnotateStrikethrough:
    if (cmd.arg)
      addAnnotation(PDF_ANNOT_STRIKE_OUT, *cmd.arg);
    break;
  case Action::AnnotateUnderline:
    if (cmd.arg)
      addAnnotation(PDF_ANNOT_UNDERLINE, *cmd.arg);
    break;
  case Action::AnnotateRemove:
    removeAnnotation();
    break;

  case Action::Cancel:
    selection_controller_.reset();
    search_controller_.hideSearchResults();
    emitSearchState(false);
    event_bus_.emit(core::Events::UI::SetPendingKeys, std::string(""));
    break;
  }
}

void DocumentView::panBy(sf::Vector2f delta) {
  pending_page_scroll_ = delta;
  scroll_to_ = ScrollTo::PAN;
}

void DocumentView::zoomBy(float delta) {
  view_controller_.setZoom(view_controller_.getState().zoom + delta);
  event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);
}

void DocumentView::fitPage() {
  const pdf::PdfRenderKey
      base_key{layout_manager_.getAnchorPage(), 1.f, view_controller_.getState().rotate, recolor_};
  const auto page_dims = scheduler_.getPageSize(base_key);
  if (page_dims.x <= 0 || page_dims.y <= 0)
    return;

  const float viewable_h = window_size_.y - utils::CMDLINE_HEIGHT;
  const float viewable_w = window_size_.x;
  const float zoom_x = viewable_w / static_cast<float>(page_dims.x);
  const float zoom_y = viewable_h / static_cast<float>(page_dims.y);
  view_controller_.setZoom(std::min(zoom_x, zoom_y));
  event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);
}

void DocumentView::fitWidth() {
  const pdf::PdfRenderKey
      base_key{layout_manager_.getAnchorPage(), 1.f, view_controller_.getState().rotate, recolor_};
  const auto page_dims = scheduler_.getPageSize(base_key);
  if (page_dims.x <= 0)
    return;

  view_controller_.setZoom(window_size_.x / static_cast<float>(page_dims.x));
  event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);
}

void DocumentView::gotoPage(std::optional<std::size_t> one_based, std::size_t fallback) {
  if (!one_based) {
    pending_page_swtich_ = fallback;
    return;
  }
  const std::size_t index = *one_based > 0 ? *one_based - 1 : 0;
  pending_page_swtich_ = std::min(index, document_.pageCount() - 1);
}

void DocumentView::stepSearch(bool forward) {
  const std::size_t anchor_page = layout_manager_.getAnchorPage();
  const auto page = forward ? search_controller_.goNext(anchor_page)
                            : search_controller_.goPrev(anchor_page);
  if (page)
    pending_page_swtich_ = page;
  emitSearchState(true);
}

void DocumentView::copySelection() {
  if (selection_controller_.singlePointClick()) {
    fz_image *img = selection_controller_.getSelectedImage();
    if (img) {
      const bool ok = utils::copyImageToClipboard(document_.cloneContext().get(), img);
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::string(ok ? "Copied image to clipboard" : "Failed to copy image"));
    }

    return;
  }

  if (!selection_controller_.isShowingSelection())
    return;

  const std::string text = selection_controller_.copySelection();
  if (!text.empty()) {
    clip::set_text(text);
    event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("Copied selected text to clipboard"));
  }

  selection_controller_.reset();
}

void DocumentView::emitSearchState(bool show) {
  const std::size_t curr = search_controller_.getCurrSearchResult();
  const std::size_t total = search_controller_.getTotalSearchResult();
  event_bus_.emit(core::Events::UI::SetPdfSearchState, std::make_pair(curr, show ? total : 0));
}

void DocumentView::addAnnotation(enum pdf_annot_type type, int color_index) {
  if (color_index < 0 || color_index >= static_cast<int>(annot_colors_.size()))
    return;

  if (selection_controller_.singlePointClick()) {
    const auto location = selection_controller_.getSelectionStart();
    if (document_
            .replaceAnnotations(location.first, location.second, type, annot_colors_[color_index]))
      onAnnotate({location.first});
    return;
  }

  onAnnotate(document_.createAnnotations(type, annot_colors_[color_index]));
}

void DocumentView::removeAnnotation() {
  if (!selection_controller_.singlePointClick())
    return;

  const auto location = selection_controller_.getSelectionStart();
  if (document_.removeAnnotations(location.first, location.second))
    onAnnotate({location.first});
}

void DocumentView::onResize(const sf::Vector2f &size) {
  window_size_ = size;
  view_controller_.setWindowSize(size);
  layout_manager_.setWindowSize(size);
  draw_flag_ = true;
}

void DocumentView::onOpenDocument(const std::string &filepath) {
  std::string absolute_path = utils::resolvePath(filepath);
  scheduler_.quiesce();
  try {
    document_.openDocument(absolute_path);
    scheduler_.clearCache();

    resetView();
    pending_zoom_update_.reset();
    pending_rotate_update_.reset();
    pending_page_swtich_ = 0;

    event_bus_.emit(core::Events::UI::SetPdfPath, absolute_path);
    event_bus_
        .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(static_cast<size_t>(0), document_.pageCount()));
    event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);

    file_history_.add(absolute_path);
    bookmark_manager_.setDocumentPath(absolute_path);
  } catch (const std::runtime_error &e) {
    scheduler_.resume();
    resetView();
    document_.closeDocument();
    bookmark_manager_.resetPath();
    draw_flag_ = true;
    event_bus_.emit(core::Events::UI::SetPdfPath, std::string("[No document open]"));
    event_bus_
        .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(static_cast<std::size_t>(0), static_cast<std::size_t>(0)));
    event_bus_.emit(core::Events::UI::SetNotifMsg, std::string(e.what()));
  }

  scheduler_.resume();
}

void DocumentView::onCloseDocument() {
  if (!document_.isOpen())
    return;

  resetView();
  document_.closeDocument();
  bookmark_manager_.resetPath();
  draw_flag_ = true;
  event_bus_.emit(core::Events::UI::SetPdfPath, std::string("[No document open]"));
  event_bus_
      .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(static_cast<std::size_t>(0), static_cast<std::size_t>(0)));
}

void DocumentView::onSwitchPage(int page_idx) {
  if (!canWorkWithDocument()) {
    event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
    return;
  }

  if (page_idx < 0 || page_idx >= static_cast<int>(document_.pageCount())) {
    event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("Page number out of range"));
    return;
  }

  std::size_t anchor_page = static_cast<std::size_t>(page_idx);
  VisualInfo view_state = view_controller_.getState();
  requestVisiblePages(anchor_page, view_state.zoom, view_state.rotate, recolor_);
  layout_manager_.setAnchorPage(anchor_page);
  event_bus_
      .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(anchor_page + 1, document_.pageCount()));
}

void DocumentView::onSearchPage(const std::u32string &text) {
  if (!canWorkWithDocument()) {
    event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document open to search"));
    return;
  }

  auto closest_page = search_controller_.search(text, layout_manager_.getAnchorPage(), document_);
  std::size_t curr = search_controller_.getCurrSearchResult();
  std::size_t total = search_controller_.getTotalSearchResult();

  if (!closest_page) {
    event_bus_.emit(core::Events::UI::SetPdfSearchState, std::make_pair(curr, total));
    event_bus_
        .emit(core::Events::UI::SetNotifMsg, std::string("No match found for: ") + utf8::utf32to8(text));
    return;
  }

  if (closest_page != static_cast<int>(layout_manager_.getAnchorPage()))
    pending_page_swtich_ = (*closest_page);

  event_bus_.emit(core::Events::UI::SetPdfSearchState, std::make_pair(curr, total));
}

void DocumentView::onAnnotate(std::vector<std::size_t> pages) {
  if (!canWorkWithDocument())
    return;

  for (auto page : pages)
    pages_[page].reset(false);
  scheduler_.refreshPages(pages);
  selection_controller_.reset();
  event_bus_.emit(core::Events::UI::SetPdfEditMark, document_.hasChanges());
}

void DocumentView::onAuthenticate() {
  resetView();

  event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::PdfView);
  event_bus_
      .emit(core::Events::UI::SetPdfPageNumber, std::make_pair(static_cast<size_t>(0), document_.pageCount()));
  event_bus_.emit(core::Events::UI::SetPdfPageZoom, view_controller_.getState().zoom);
}

void DocumentView::registerEvents() {
  event_bus_
      .subscribe<std::string>(core::Events::Cmd::OpenDocument, [this](const std::string &filepath) {
        onOpenDocument(filepath);
      });

  event_bus_.subscribe<bool>(core::Events::Cmd::ReloadDocument, [this](bool) {
    if (!document_.isOpen()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document open to reload"));
      return;
    }

    const auto view_state = view_controller_.getState();
    std::size_t curr_page = layout_manager_.getAnchorPage();
    const auto scroll = getPageOffsetFromCenter(curr_page);
    onOpenDocument(document_.getFilePath());
    pending_zoom_update_ = view_state.zoom;
    pending_rotate_update_ = view_state.rotate % 4;
    pending_page_swtich_ = curr_page;
    pending_page_scroll_ = scroll;
    scroll_to_ = ScrollTo::RELOAD;
    event_bus_.emit(core::Events::UI::SetPdfEditMark, document_.hasChanges());
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::CloseDocument, [this](bool) { onCloseDocument(); });

  event_bus_.subscribe<int>(core::Events::Cmd::SwitchPage, [this](int page_num) {
    pending_page_swtich_ = page_num - 1;
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::Highlight, [this](bool) {
    search_controller_.showSearchResults();
  });
  event_bus_.subscribe<bool>(core::Events::Cmd::NoHighlight, [this](bool) {
    search_controller_.hideSearchResults();
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::LayoutSinglePage, [this](bool) {
    layout_manager_.setLayoutMode(pdf::PdfLayoutManager::Mode::SinglePage);
  });
  event_bus_.subscribe<bool>(core::Events::Cmd::LayoutScroll, [this](bool) {
    layout_manager_.setLayoutMode(pdf::PdfLayoutManager::Mode::Scrolling);
  });

  event_bus_
      .subscribe<std::string>(core::Events::Dialog::SubmitPassword, [this](std::string password) {
        if (document_.authenticate(password))
          onAuthenticate();
        else
          event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::PasswordDialog);
      });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::MarkAdd, [this](const std::string &label) {
    if (!canWorkWithDocument()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }

    const auto anchor = layout_manager_.getAnchorPage();
    const auto local_pos = pages_[anchor].inverseTransformPos({0.f, 0.f});

    const auto state = view_controller_.getState();
    const bool ok = global_marks_.addMark(
        label, document_.getFilePath(), anchor + 1, local_pos.x, local_pos.y, state.zoom, state.rotate
    );

    if (ok)
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::format("Global mark \"{}\" added", label));
    else
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Global mark with name \"{}\" already exists", label));
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::MarkDel, [this](const std::string &name) {
    const bool ok = global_marks_.remove(name);
    if (ok)
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Global mark \"{}\" deleted", name));
    else
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Global mark \"{}\" does not exist", name));
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::MarkJump, [this](const std::string &name) {
    const auto mark = global_marks_.getMark(name);
    if (!mark) {
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Global mark \"{}\" does not exist", name));
      return;
    }

    if (document_.isOpen() && document_.getFilePath() == mark->doc_path) {
      pending_page_swtich_ = mark->page - 1;
      pending_page_scroll_ = {mark->x, mark->y};
      scroll_to_ = ScrollTo::BOOKMARK;
    } else {
      onOpenDocument(mark->doc_path);
      pending_zoom_update_ = mark->zoom;
      pending_rotate_update_ = mark->rotate % 4;
      pending_page_swtich_ = mark->page - 1;
      pending_page_scroll_ = {mark->x, mark->y};
      scroll_to_ = ScrollTo::BOOKMARK;
    }
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::MarkClear, [this](bool) { global_marks_.clear(); });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::BmarkAdd, [this](const std::string &label) {
    if (!canWorkWithDocument()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }

    const auto anchor = layout_manager_.getAnchorPage();
    const auto local_pos = pages_[anchor].inverseTransformPos({0.f, 0.f});

    const auto state = view_controller_.getState();
    const std::string display_label = label.empty() ? "Page " + std::to_string(anchor + 1) : label;

    auto res =
        bookmark_manager_
            .addBookmark(anchor + 1, local_pos.x, local_pos.y, state.zoom, state.rotate, display_label);

    if (res == core::BookmarkManager::AddResult::DuplicateLabel)
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Bookmark with name \"{}\" already exists", display_label));
    else if (res == core::BookmarkManager::AddResult::Ok)
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Bookmark \"{}\" added", display_label));
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::BmarkDel, [this](const std::string &label) {
    if (!canWorkWithDocument()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }

    if (bookmark_manager_.removeBookmark(label))
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::format("Bookmark \"{}\" deleted", label));
    else
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Bookmark \"{}\" does not exist", label));
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::BmarkClear, [this](bool) {
    if (!canWorkWithDocument()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }

    const int count = bookmark_manager_.removeAllBookmarks();
    event_bus_
        .emit(core::Events::UI::SetNotifMsg, std::format("Removed {} bookmarks from document", count));
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::BmarkJump, [this](const std::string &label) {
    if (!canWorkWithDocument()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }

    const auto bmark = bookmark_manager_.getBookmarkByLabel(label);
    if (!bmark) {
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::format("Bookmark \"{}\" does not exist", label));
      return;
    }

    pending_page_swtich_ = bmark->page - 1;
    pending_page_scroll_ = {bmark->x, bmark->y};
    pending_zoom_update_ = bmark->zoom;
    pending_rotate_update_ = bmark->rotate;
    scroll_to_ = ScrollTo::BOOKMARK;
  });

  event_bus_.subscribe<
      const std::u32string &>(core::Events::Cmd::Search, [this](const std::u32string &text) {
    onSearchPage(text);
  });

  event_bus_.subscribe<ui::UIElements>(core::Events::UI::SetFocus, [this](ui::UIElements focus) {
    bool prev = should_take_input_;
    should_take_input_ = focus == ui::UIElements::PdfView;
    focus_update_ = prev != should_take_input_;
  });

  event_bus_.subscribe<
      ui::ContextMenu::
          Action>(core::Events::UI::ContextMenuAction, [this](ui::ContextMenu::Action action) {
    switch (action) {
    case ui::ContextMenu::Action::CopyImage:
      selection_controller_.setSelectionStart(last_right_click_page_, last_right_click_pos_);
      selection_controller_.setSelectionEnd(last_right_click_page_, last_right_click_pos_);
      copySelection();
      break;
    case ui::ContextMenu::Action::CopySelection:
      copySelection();
      break;
    case ui::ContextMenu::Action::RemoveAnnotation:
      selection_controller_.setSelectionStart(last_right_click_page_, last_right_click_pos_);
      selection_controller_.setSelectionEnd(last_right_click_page_, last_right_click_pos_);
      removeAnnotation();
      break;
    default:
      break;
    }
  });

  event_bus_.subscribe<
      ui::ContextMenu::
          AnnotatePayload>(core::Events::UI::ContextMenuAction, [this](ui::ContextMenu::AnnotatePayload annot) {
    int color_idx = static_cast<int>(std::get<2>(annot)) -
                    static_cast<int>(ui::ContextMenu::Action::Color1);
    if (std::get<0>(annot) == ui::ContextMenu::Context::Annotation) {
      selection_controller_.setSelectionStart(last_right_click_page_, last_right_click_pos_);
      selection_controller_.setSelectionEnd(last_right_click_page_, last_right_click_pos_);
    }

    switch (std::get<1>(annot)) {
    case ui::ContextMenu::Action::Highlight:
      addAnnotation(PDF_ANNOT_HIGHLIGHT, color_idx);
      break;
    case ui::ContextMenu::Action::Strikethrough:
      addAnnotation(PDF_ANNOT_STRIKE_OUT, color_idx);
      break;
    case ui::ContextMenu::Action::Underline:
      addAnnotation(PDF_ANNOT_UNDERLINE, color_idx);
      break;
    default:
      break;
    }
  });
}

void DocumentView::registerKeybindings() {
  using Key = sf::Keyboard::Key;

  input_handler_.bind({{Key::H}}, Action::PanLeft);
  input_handler_.bind({{Key::L}}, Action::PanRight);
  input_handler_.bind({{Key::K}}, Action::PanUp);
  input_handler_.bind({{Key::J}}, Action::PanDown);

  input_handler_.bind({{Key::Left}}, Action::PanLeft);
  input_handler_.bind({{Key::Right}}, Action::PanRight);
  input_handler_.bind({{Key::Up}}, Action::PanUp);
  input_handler_.bind({{Key::Down}}, Action::PanDown);

  input_handler_.bind({{Key::U}}, Action::PrevPage);
  input_handler_.bind({{Key::D}}, Action::NextPage);

  input_handler_.bind({{Key::PageUp}}, Action::PrevPage);
  input_handler_.bind({{Key::PageDown}}, Action::NextPage);

  input_handler_.bind({{Key::U, true}}, Action::HalfPageUp);
  input_handler_.bind({{Key::D, true}}, Action::HalfPageDown);
  input_handler_.bind({{Key::G}, {Key::G}}, Action::FirstPage);
  input_handler_.bind({{Key::G, false, true}}, Action::LastPage);

  input_handler_.bind({{Key::Equal, true}}, Action::ZoomIn);
  input_handler_.bind({{Key::Hyphen, true}}, Action::ZoomOut);
  input_handler_.bind({{Key::F}}, Action::FitPage);
  input_handler_.bind({{Key::W}}, Action::FitWidth);

  input_handler_.bind({{Key::R}}, Action::RotateCW);
  input_handler_.bind({{Key::R, false, true}}, Action::RotateCCW);
  input_handler_.bind({{Key::I}}, Action::Recolor);

  input_handler_.bind({{Key::N}}, Action::SearchNext);
  input_handler_.bind({{Key::N, false, true}}, Action::SearchPrev);

  input_handler_.bind({{Key::Y}}, Action::CopySelection);
  input_handler_.bind({{Key::C, true, false}}, Action::CopySelection);

  for (int i = 0; i <= 4; ++i) {
    const auto digit = static_cast<Key>(static_cast<int>(Key::Num1) + i);
    input_handler_.bind({{Key::A}, {Key::H}, {digit}}, Action::AnnotateHighlight, i);
    input_handler_.bind({{Key::A}, {Key::S}, {digit}}, Action::AnnotateStrikethrough, i);
    input_handler_.bind({{Key::A}, {Key::U}, {digit}}, Action::AnnotateUnderline, i);
  }
  input_handler_.bind({{Key::A}, {Key::D}}, Action::AnnotateRemove);

  input_handler_.bind({{Key::Escape}}, Action::Cancel);
}

bool DocumentView::canWorkWithDocument() const {
  return document_.isOpen() && !document_.needsAuth();
}

float DocumentView::getAnchorPageHeight() const {
  const auto state = view_controller_.getState();
  const auto size = scheduler_.getPageSize(
      {layout_manager_.getAnchorPage(), state.zoom, state.rotate, recolor_}
  );
  return static_cast<float>(size.y);
}

sf::Vector2f DocumentView::getSearchResultPos(std::size_t anchor_page) const {
  const sf::Vector2f pos = pages_[anchor_page].getSearchResultPosition(
      search_controller_.getLocalSearchResult()
  );
  return pos;
}

sf::Vector2f DocumentView::getPageOffsetFromCenter(std::size_t page_idx) const {
  const auto &page = pages_[page_idx];
  if (!page.hasTexture())
    return {0.f, 0.f};

  return pages_[page_idx].inverseTransformPos({0.f, 0.f});
}

void DocumentView::renderRequestedPages() {
  const VisualInfo view_state = view_controller_.getState();
  for (std::size_t i = layout_manager_.getFrontPage(); i <= layout_manager_.getBackPage(); i++) {
    pdf::PdfRenderKey target_key = {i, view_state.zoom, view_state.rotate, recolor_};
    if (pages_[i].hasTexture() && pages_[i].getKey() == target_key) {
      pages_[i].setScale({1.f, 1.f});
      continue;
    }

    auto texture = scheduler_.getTexture(target_key);
    if (!texture) {
      if (!view_controller_.isUpdatePending())
        scheduler_.request(target_key);
      continue;
    }

    pages_[i].setTexture(std::move(texture));
    pages_[i].setKey(target_key);

    pages_[i].setScale({1.f, 1.f});
    pages_[i].setRotation(0);

    view_controller_.setSyncDirty();
    layout_manager_.setPagePosDirty();
  }
}

void DocumentView::requestVisiblePages(std::size_t anchor, float zoom, int rotate, bool recolor) {
  if (!canWorkWithDocument())
    return;

  scheduler_.request({anchor, zoom, rotate, recolor});
  const PageRange visible = computeVisibleRange(anchor, zoom, rotate);
  const PageRange retained = computeRetainedRange(visible);

  releaseOutOfWindowPages(visible, retained, {anchor, zoom, rotate, recolor});
  kept_range_ = retained;

  auto requestIfStale = [&](int i) {
    const pdf::PdfRenderKey key{static_cast<std::size_t>(i), zoom, rotate, recolor};
    if (pages_[i].hasTexture() && pages_[i].getKey() == key)
      return;
    scheduler_.request(key);
  };

  const int anchor_idx = static_cast<int>(anchor);
  for (int d = 1; anchor_idx + d <= visible.back || anchor_idx - d >= visible.front; ++d) {
    if (anchor_idx + d <= visible.back)
      requestIfStale(anchor_idx + d);
    if (anchor_idx - d >= visible.front)
      requestIfStale(anchor_idx - d);
  }

  layout_manager_.setFrontPage(static_cast<std::size_t>(visible.front));
  layout_manager_.setBackPage(static_cast<std::size_t>(visible.back));
}

DocumentView::PageRange
DocumentView::computeVisibleRange(std::size_t anchor, float zoom, int rotate) const {
  const int page_count = static_cast<int>(document_.pageCount());

  auto heightOf = [&](int page) {
    return static_cast<int>(
        scheduler_.getPageSize({static_cast<std::size_t>(page), zoom, rotate, false}).y
    );
  };

  PageRange range{static_cast<int>(anchor), static_cast<int>(anchor)};
  int total_height = heightOf(range.front);

  while (total_height <= window_size_.y) {
    bool expanded = false;

    if (range.back + 1 < page_count) {
      total_height += heightOf(++range.back);
      expanded = true;
    }
    if (range.front > 0) {
      total_height += heightOf(--range.front);
      expanded = true;
    }
    if (!expanded)
      break;
  }

  range.back = std::min(range.back + PREFETCH_COUNT_, page_count - 1);
  range.front = std::max(range.front - PREFETCH_COUNT_, 0);
  return range;
}

DocumentView::PageRange DocumentView::computeRetainedRange(PageRange visible) const {
  const int page_count = static_cast<int>(document_.pageCount());
  const int budget = static_cast<int>(std::max<std::size_t>(config_.page_cache_size, 1));

  PageRange range = visible;
  while (range.size() < budget) {
    bool expanded = false;

    if (range.back + 1 < page_count) {
      ++range.back;
      expanded = true;
    }
    if (range.front > 0 && range.size() < budget) {
      --range.front;
      expanded = true;
    }
    if (!expanded)
      break;
  }
  return range;
}

void DocumentView::releaseOutOfWindowPages(
    PageRange visible, PageRange retained, const pdf::PdfRenderKey &target
) {
  if (!kept_range_)
    return;

  const int lo = std::max(kept_range_->front, 0);
  const int hi = std::min(kept_range_->back, static_cast<int>(pages_.size()) - 1);

  for (int i = lo; i <= hi; ++i) {
    auto &page = pages_[i];

    if (!retained.contains(i)) {
      page.reset();
      continue;
    }

    const pdf::PdfRenderKey
        key{static_cast<std::size_t>(i), target.zoom, target.rotate, target.recolor};
    if (!visible.contains(i) && page.hasTexture() && !(page.getKey() == key))
      page.reset();
  }
}

void DocumentView::addScrollImpulse(sf::Vector2f impulse) {
  if (impulse.x * scroll_velocity_.x < 0.f)
    scroll_velocity_.x = 0.f;
  if (impulse.y * scroll_velocity_.y < 0.f)
    scroll_velocity_.y = 0.f;
  scroll_velocity_ += impulse;
}

void DocumentView::applyScrollMomentum() {
  const float dt = std::min(momentum_clock_.restart().asSeconds(), 0.05f);

  if (scroll_velocity_ == sf::Vector2f{0.f, 0.f})
    return;

  if (pending_page_scroll_ && scroll_to_ != ScrollTo::PAN) {
    scroll_velocity_ = {0.f, 0.f};
    return;
  }

  const float decay = std::exp(-MOMENTUM_FRICTION_ * dt);
  const sf::Vector2f step = scroll_velocity_ * ((1.f - decay) / MOMENTUM_FRICTION_);
  scroll_velocity_ *= decay;

  const float speed_sq = scroll_velocity_.x * scroll_velocity_.x +
                         scroll_velocity_.y * scroll_velocity_.y;
  if (speed_sq < MOMENTUM_MIN_SPEED_ * MOMENTUM_MIN_SPEED_)
    scroll_velocity_ = {0.f, 0.f};

  if (pending_page_scroll_)
    *pending_page_scroll_ += step;
  else
    panBy(step);
}

void DocumentView::resetView() {
  if (!canWorkWithDocument())
    return;

  pages_.clear();
  for (std::size_t i = 0; i < document_.pageCount(); i++) {
    pages_.emplace_back(dummy_, selection_box_color_, search_box_color_, selected_search_box_color_);
    const auto &bounds = document_.getPage(i).getPageBounds();
    float width = bounds.x1 - bounds.x0;
    float height = bounds.y1 - bounds.y0;
    pages_[i].setPageShapeSize({width, height});
  }
  pages_.shrink_to_fit();

  scroll_velocity_ = {0.f, 0.f};

  layout_manager_.reset();
  layout_manager_.setPageWithMaxWidth(document_.pageWithMaxWidth());
  view_controller_.reset();
  search_controller_.reset();
  selection_controller_.reset();
  emitSearchState(false);

  draw_flag_ = true;
  event_bus_.emit(core::Events::UI::SetPendingKeys, std::string(""));
}

bool DocumentView::isPageSwitchAction(Action action) {
  switch (action) {
  case Action::NextPage:
  case Action::PrevPage:
  case Action::HalfPageUp:
  case Action::HalfPageDown:
  case Action::FirstPage:
  case Action::LastPage:
    return true;
  default:
    return false;
  }
}

} // namespace ui
