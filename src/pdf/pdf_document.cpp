#include <stdexcept>

#include "pdf/pdf_document.h"
#include "pdf/pdf_page.h"

namespace pdf {

PdfDocument::PdfDocument() {
  locks_ = {};
  locks_.user = this;
  locks_.lock = &PdfDocument::lockMutex;
  locks_.unlock = &PdfDocument::unlockMutex;

  ctx_ = fz_new_context(nullptr, &locks_, FZ_STORE_DEFAULT);
  if (!ctx_)
    throw std::runtime_error("Failed to create MuPDF context");

  fz_try(ctx_) fz_register_document_handlers(ctx_);
  fz_catch(ctx_) {
    fz_drop_context(ctx_);
    ctx_ = nullptr;
    throw std::runtime_error("Failed to register document handlers");
  }
}

void PdfDocument::openDocument(const std::string &filepath) {
  closeDocument();

  fz_var(doc_);
  fz_try(ctx_) doc_ = fz_open_document(ctx_, filepath.c_str());
  fz_catch(ctx_) throw std::runtime_error("Failed to open document: " + filepath);

  filepath_ = filepath;
  is_edited_ = false;

  if (fz_needs_password(ctx_, doc_)) {
    requires_password_ = true;
    return;
  }

  loadPages();
}

bool PdfDocument::authenticate(const std::string &password) {
  if (!doc_)
    return false;

  if (!requires_password_)
    return true;

  int ok = 0;

  fz_try(ctx_) ok = fz_authenticate_password(ctx_, doc_, password.c_str());
  fz_catch(ctx_) return false;

  if (!ok)
    return false;

  requires_password_ = false;
  loadPages();
  return true;
}

void PdfDocument::closeDocument() {
  pages_.clear();

  if (doc_) {
    fz_drop_document(ctx_, doc_);
    doc_ = nullptr;
  }

  fz_empty_store(ctx_);

  requires_password_ = false;
  page_count_ = 0;
  page_with_max_width_ = 0;
}

void PdfDocument::reloadDocument() {
  if (!doc_ || filepath_.empty())
    return;
  openDocument(filepath_);
}

std::size_t PdfDocument::pageWithMaxWidth() const {
  if (!doc_)
    return 0;
  return page_with_max_width_;
}

std::string &PdfDocument::getFilePath() {
  return filepath_;
}

PdfPage &PdfDocument::getPage(std::size_t page_idx) {
  return pages_[page_idx];
}

std::vector<fz_rect> PdfDocument::searchPage(std::size_t page_idx, const std::string &needle) {
  std::vector<fz_rect> rects;
  if (!doc_ || page_idx >= pages_.size() || needle.empty())
    return rects;

  PdfPage &page = pages_[page_idx];
  loadPageContent(page_idx);

  const std::vector<fz_quad> quads = page.searchText(ctx_, needle);
  rects.reserve(quads.size());
  for (const fz_quad &q : quads)
    rects.push_back(fz_rect_from_quad(q));

  return rects;
}

const std::vector<fz_quad> *PdfDocument::getSelectionBoxesFromPage(
    std::size_t page_idx,
    PdfSelectionDirection direction,
    const std::optional<sf::Vector2f> &mouse_pos1,
    const std::optional<sf::Vector2f> &mouse_pos2
) {
  if (!doc_ || page_idx >= pages_.size())
    return nullptr;

  PdfPage &page = pages_[page_idx];
  loadPageContent(page_idx);

  const auto pts = selectionPoints(page_idx, direction, mouse_pos1, mouse_pos2);
  if (!pts)
    return nullptr;

  return &page.selectPage(ctx_, pts->first, pts->second);
}

std::string PdfDocument::copySelectionFromPage(
    std::size_t page_idx,
    PdfSelectionDirection direction,
    const std::optional<sf::Vector2f> &mouse_pos1,
    const std::optional<sf::Vector2f> &mouse_pos2
) {
  if (!doc_ || page_idx >= pages_.size())
    return {};

  PdfPage &page = pages_[page_idx];
  loadPageContent(page_idx);

  const auto pts = selectionPoints(page_idx, direction, mouse_pos1, mouse_pos2);
  if (!pts)
    return {};
  return page.copySelection(ctx_, pts->first, pts->second);
}

const std::vector<OutlineEntry> &PdfDocument::getOutline() const {
  return outline_;
}

bool PdfDocument::isOpen() const {
  return doc_;
}

bool PdfDocument::needsAuth() const {
  return doc_ && requires_password_;
}

bool PdfDocument::hasChanges() const {
  return is_edited_;
}

void PdfDocument::loadPageContent(std::size_t idx) {
  if (pages_[idx].isContentLoaded())
    return;

  fz_stext_options opts = {0};
  opts.flags = FZ_STEXT_PRESERVE_IMAGES;

  fz_page *page = nullptr;
  fz_stext_page *stext = nullptr;
  fz_link *links = nullptr;

  fz_var(page);
  fz_var(stext);
  fz_var(links);

  fz_try(ctx_) {
    page = fz_load_page(ctx_, doc_, idx);
    stext = fz_new_stext_page_from_page(ctx_, page, &opts);
    links = fz_load_links(ctx_, page);

    pages_[idx].loadContent(ctx_, doc_, FzStextPagePtr(stext, FzStextDeleter{ctx_}), links);
  }
  fz_always(ctx_) {
    if (page)
      fz_drop_page(ctx_, page);
    if (links)
      fz_drop_link(ctx_, links);
  }
  fz_catch(ctx_) throw std::runtime_error("Failed to load text from page");
}

void PdfDocument::saveChanges(const std::filesystem::path &path) {
  fz_try(ctx_) {
    pdf_write_options opts = pdf_default_write_options;
    pdf_document *pdf = pdf_specifics(ctx_, doc_);
    if (!pdf)
      return;
    if (path == "")
      pdf_save_document(ctx_, pdf, filepath_.c_str(), &opts);
    else
      pdf_save_document(ctx_, pdf, path.c_str(), &opts);
  }
  fz_catch(ctx_) throw std::runtime_error("Failed to save changes in document");
}

std::vector<std::size_t>
PdfDocument::createAnnotations(enum pdf_annot_type type, const sf::Color &color) {
  std::vector<std::size_t> changed;
  if (!doc_)
    return changed;

  for (std::size_t i = 0; i < pages_.size(); ++i) {
    PdfPage &page = pages_[i];
    if (!page.hasSelections())
      continue;

    const std::vector<fz_quad> &quads = page.getSelectionFzQuads();
    if (!quads.empty() && addAnnotationInPage(i, quads, type, color)) {
      page.clearSelections();
      changed.push_back(i);
    }
  }

  is_edited_ = is_edited_ ? true : !changed.empty();

  return changed;
}

bool PdfDocument::replaceAnnotations(
    std::size_t page_idx,
    const sf::Vector2f &page_loc,
    enum pdf_annot_type type,
    const sf::Color &color
) {
  if (!doc_ || page_idx >= pages_.size())
    return false;

  const fz_point pt = fz_make_point(page_loc.x, page_loc.y);
  const bool ok = replaceAnnotationsInPage(page_idx, pt, type, color);

  if (ok)
    is_edited_ = true;

  return ok;
}

bool PdfDocument::removeAnnotations(std::size_t page_idx, const sf::Vector2f &page_loc) {
  if (!doc_ || page_idx >= pages_.size())
    return false;

  const fz_point pt = fz_make_point(page_loc.x, page_loc.y);
  const bool ok = removeAnnotationsInPage(page_idx, pt);

  if (ok)
    is_edited_ = true;

  return ok;
}

bool PdfDocument::mouseInAnnotation(std::size_t page_idx, const sf::Vector2f &page_loc) {
  if (!doc_ || page_idx >= pages_.size())
    return false;

  pdf_document *pdf = pdf_specifics(ctx_, doc_);
  if (!pdf)
    return false;

  const fz_point pt = fz_make_point(page_loc.x, page_loc.y);
  pdf_page *ppage = nullptr;
  bool found = false;
  fz_var(ppage);
  fz_var(found);

  fz_try(ctx_) {
    ppage = pdf_load_page(ctx_, pdf, static_cast<int>(page_idx));
    found = findAnnotAt(ppage, pt) != nullptr;
  }
  fz_always(ctx_) {
    if (ppage)
      pdf_drop_page(ctx_, ppage);
  }
  fz_catch(ctx_) throw std::runtime_error("Error while finding annotations in page");

  return found;
}

void PdfDocument::clearSelections() {
  for (auto &page : pages_) {
    if (page.hasSelections())
      page.clearSelections();
  }
}

std::size_t PdfDocument::pageCount() const {
  return page_count_;
}

FzContextPtr PdfDocument::cloneContext() const {
  return FzContextPtr(fz_clone_context(ctx_), &fz_drop_context);
}

fz_document *PdfDocument::getDoc() const {
  return doc_;
}

PdfDocument::~PdfDocument() {
  closeDocument();

  if (ctx_) {
    fz_drop_context(ctx_);
    ctx_ = nullptr;
  }
}

void PdfDocument::lockMutex(void *user, int lock) {
  static_cast<PdfDocument *>(user)->mutexes_[lock].lock();
}

void PdfDocument::unlockMutex(void *user, int lock) {
  static_cast<PdfDocument *>(user)->mutexes_[lock].unlock();
}

void PdfDocument::loadPages() {
  fz_try(ctx_) page_count_ = fz_count_pages(ctx_, doc_);
  fz_catch(ctx_) throw std::runtime_error("Failed to count number of pages");

  int max_width = 0;
  page_with_max_width_ = 0;

  pages_.reserve(page_count_);
  for (std::size_t i = 0; i < page_count_; ++i) {
    fz_page *page = nullptr;

    fz_var(page);
    fz_try(ctx_) {
      page = fz_load_page(ctx_, doc_, static_cast<int>(i));

      fz_rect bounds = fz_bound_page(ctx_, page);

      int width = static_cast<int>(std::abs(bounds.x1 - bounds.x0));

      if (width > max_width) {
        max_width = width;
        page_with_max_width_ = i;
      }

      pages_.emplace_back(i, bounds);
    }
    fz_always(ctx_) if (page) fz_drop_page(ctx_, page);
    fz_catch(ctx_) throw std::runtime_error("Failed to open PDF page");
  }
}

void PdfDocument::loadOutline() {
  outline_.clear();
  fz_outline *root = nullptr;

  fz_try(ctx_) root = fz_load_outline(ctx_, doc_);
  fz_catch(ctx_) return;

  if (!root)
    return;

  std::vector<int> counters;

  std::function<void(fz_outline *, int)> walk = [&](fz_outline *node, int depth) {
    if (depth >= static_cast<int>(counters.size()))
      counters.resize(depth + 1, 0);
    counters.resize(depth + 1);

    while (node) {
      counters[depth]++;

      std::string index;
      for (int i = 0; i <= depth; i++) {
        if (i > 0)
          index += '.';
        index += std::to_string(counters[i]);
      }

      int page_num = fz_page_number_from_location(ctx_, doc_, node->page);
      outline_.emplace_back(index, node->title ? node->title : "(untitled)", page_num);

      if (node->down)
        walk(node->down, depth + 1);

      node = node->next;
    }
  };

  walk(root, 0);
  fz_drop_outline(ctx_, root);
}

std::optional<std::pair<fz_point, fz_point>> PdfDocument::selectionPoints(
    std::size_t page_idx,
    PdfSelectionDirection direction,
    const std::optional<sf::Vector2f> &mouse_pos1,
    const std::optional<sf::Vector2f> &mouse_pos2
) const {
  const fz_rect bounds = pages_[page_idx].getPageBounds();
  fz_point a = fz_make_point(bounds.x0, bounds.y0);
  fz_point b = fz_make_point(bounds.x1, bounds.y1);

  switch (direction) {
  case PdfSelectionDirection::ALL:
    break;
  case PdfSelectionDirection::UP:
    if (!mouse_pos1)
      return std::nullopt;
    b = fz_make_point(mouse_pos1->x, mouse_pos1->y);
    break;
  case PdfSelectionDirection::DOWN:
    if (!mouse_pos1)
      return std::nullopt;
    a = fz_make_point(mouse_pos1->x, mouse_pos1->y);
    break;
  case PdfSelectionDirection::INSIDE:
    if (!mouse_pos1 || !mouse_pos2)
      return std::nullopt;
    a = fz_make_point(mouse_pos1->x, mouse_pos1->y);
    b = fz_make_point(mouse_pos2->x, mouse_pos2->y);
    if (b.y < a.y || (b.y == a.y && b.x < a.x))
      std::swap(a, b);
    break;
  }
  return std::make_pair(a, b);
}

pdf_annot *PdfDocument::findAnnotAt(pdf_page *page, const fz_point &pt) const {
  pdf_annot *target = nullptr;
  for (pdf_annot *a = pdf_first_annot(ctx_, page); a; a = pdf_next_annot(ctx_, a)) {
    const enum pdf_annot_type t = pdf_annot_type(ctx_, a);
    if (t == PDF_ANNOT_WIDGET || t == PDF_ANNOT_POPUP)
      continue;

    const fz_rect bounds = pdf_bound_annot(ctx_, a);
    if (!fz_is_point_inside_rect(pt, fz_expand_rect(bounds, 1.0f)))
      continue;

    const int qn = pdf_annot_quad_point_count(ctx_, a);
    for (int k = 0; k < qn; ++k) {
      if (fz_is_point_inside_quad(pt, pdf_annot_quad_point(ctx_, a, k))) {
        target = a;
        break;
      }
    }
  }

  return target;
}

bool PdfDocument::addAnnotationInPage(
    std::size_t page_idx,
    const std::vector<fz_quad> &quads,
    enum pdf_annot_type type,
    const sf::Color &color
) {
  pdf_document *pdf = pdf_specifics(ctx_, doc_);
  if (!pdf)
    return false;

  const float rgb[3] = {color.r / 255.f, color.g / 255.f, color.b / 255.f};
  const float opacity = color.a / 255.f;
  const fz_quad *quad_data = quads.data();
  const int n = static_cast<int>(quads.size());
  const int page_no = static_cast<int>(page_idx);

  pdf_page *page = nullptr;
  pdf_annot *annot = nullptr;
  bool ok = false;
  fz_var(page);
  fz_var(annot);
  fz_var(ok);

  fz_try(ctx_) {
    page = pdf_load_page(ctx_, pdf, page_no);
    annot = pdf_create_annot(ctx_, page, type);
    pdf_set_annot_quad_points(ctx_, annot, n, quad_data);
    pdf_set_annot_color(ctx_, annot, 3, rgb);
    pdf_set_annot_opacity(ctx_, annot, opacity);
    pdf_update_annot(ctx_, annot);
    ok = true;
  }
  fz_always(ctx_) {
    if (annot)
      pdf_drop_annot(ctx_, annot);
    if (page)
      pdf_drop_page(ctx_, page);
  }
  fz_catch(ctx_) {
    ok = false;
  }

  return ok;
}

bool PdfDocument::replaceAnnotationsInPage(
    std::size_t page_idx, const fz_point &pt, enum pdf_annot_type type, const sf::Color &color
) {
  pdf_document *pdf = pdf_specifics(ctx_, doc_);
  if (!pdf)
    return false;

  const float rgb[3] = {color.r / 255.f, color.g / 255.f, color.b / 255.f};
  const float opacity = color.a / 255.f;

  std::vector<fz_quad> quads;
  pdf_page *page = nullptr;
  pdf_annot *fresh = nullptr;
  bool ok = false;
  fz_var(page);
  fz_var(fresh);
  fz_var(ok);

  fz_try(ctx_) {
    page = pdf_load_page(ctx_, pdf, static_cast<int>(page_idx));

    pdf_annot *target = findAnnotAt(page, pt);
    if (target) {
      const int n = pdf_annot_quad_point_count(ctx_, target);
      quads.reserve(n);
      for (int i = 0; i < n; ++i)
        quads.push_back(pdf_annot_quad_point(ctx_, target, i));

      pdf_delete_annot(ctx_, page, target);

      fresh = pdf_create_annot(ctx_, page, type);
      pdf_set_annot_quad_points(ctx_, fresh, static_cast<int>(quads.size()), quads.data());
      pdf_set_annot_color(ctx_, fresh, 3, rgb);
      pdf_set_annot_opacity(ctx_, fresh, opacity);
      pdf_update_annot(ctx_, fresh);
      ok = true;
    }
  }
  fz_always(ctx_) {
    if (fresh)
      pdf_drop_annot(ctx_, fresh);
    if (page)
      pdf_drop_page(ctx_, page);
  }
  fz_catch(ctx_) ok = false;

  return ok;
}

bool PdfDocument::removeAnnotationsInPage(std::size_t page_idx, const fz_point &pt) {
  pdf_document *pdf = pdf_specifics(ctx_, doc_);
  if (!pdf)
    return false;

  pdf_page *page = nullptr;
  pdf_annot *target = nullptr;
  bool removed = false;
  fz_var(page);
  fz_var(target);
  fz_var(removed);

  fz_try(ctx_) {
    page = pdf_load_page(ctx_, pdf, static_cast<int>(page_idx));

    target = findAnnotAt(page, pt);
    if (target) {
      pdf_delete_annot(ctx_, page, target);
      removed = true;
    }
  }
  fz_always(ctx_) {
    if (page)
      pdf_drop_page(ctx_, page);
  }
  fz_catch(ctx_) removed = false;

  return removed;
}

} // namespace pdf
