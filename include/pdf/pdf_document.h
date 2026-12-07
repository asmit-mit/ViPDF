#pragma once

#include <mupdf/fitz.h>
#include <mupdf/pdf.h>

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "pdf/pdf_page.h"

namespace pdf {

using FzContextPtr = std::unique_ptr<fz_context, decltype(&fz_drop_context)>;

struct OutlineEntry {
  std::string index;
  std::string title;
  int page;

  OutlineEntry(std::string index, std::string title, int page)
      : index(std::move(index)), title(std::move(title)), page(page) {}
};

class PdfDocument {
public:
  PdfDocument();
  ~PdfDocument();

  PdfDocument(const PdfDocument &) = delete;
  PdfDocument &operator=(const PdfDocument &) = delete;

  void openDocument(const std::string &filepath);
  bool authenticate(const std::string &password);
  void closeDocument();
  void reloadDocument();

  std::string &getFilePath();
  PdfPage &getPage(std::size_t page_idx);
  std::vector<fz_rect> searchPage(std::size_t page_idx, const std::string &needle);
  const std::vector<fz_quad> *getSelectionBoxesFromPage(
      std::size_t page_idx,
      PdfSelectionDirection direction,
      const std::optional<sf::Vector2f> &mouse_pos1 = std::nullopt,
      const std::optional<sf::Vector2f> &mouse_pos2 = std::nullopt
  );
  std::string copySelectionFromPage(
      std::size_t page_idx,
      PdfSelectionDirection direction,
      const std::optional<sf::Vector2f> &mouse_pos1 = std::nullopt,
      const std::optional<sf::Vector2f> &mouse_pos2 = std::nullopt
  );

  const std::vector<OutlineEntry> &getOutline() const;

  bool isOpen() const;
  bool needsAuth() const;
  bool hasChanges() const;
  void loadPageContent(std::size_t idx);
  void saveChanges(const std::filesystem::path &path = "");

  std::vector<std::size_t> createAnnotations(enum pdf_annot_type type, const sf::Color &color);
  bool replaceAnnotations(
      std::size_t page_idx,
      const sf::Vector2f &page_loc,
      enum pdf_annot_type type,
      const sf::Color &color
  );
  bool removeAnnotations(std::size_t page_idx, const sf::Vector2f &page_loc);
  bool mouseInAnnotation(std::size_t page_idx, const sf::Vector2f &page_loc);

  void clearSelections();

  std::size_t pageWithMaxWidth() const;
  std::size_t pageCount() const;

  FzContextPtr cloneContext() const;
  fz_document *getDoc() const;

private:
  static void lockMutex(void *user, int lock);
  static void unlockMutex(void *user, int lock);

  void loadOutline();
  void loadPages();
  std::optional<std::pair<fz_point, fz_point>> selectionPoints(
      std::size_t page_idx,
      PdfSelectionDirection direction,
      const std::optional<sf::Vector2f> &mouse_pos1,
      const std::optional<sf::Vector2f> &mouse_pos2
  ) const;

  pdf_annot *findAnnotAt(pdf_page *page, const fz_point &pt) const;

  bool addAnnotationInPage(
      std::size_t page_idx,
      const std::vector<fz_quad> &quads,
      enum pdf_annot_type type,
      const sf::Color &color
  );
  bool replaceAnnotationsInPage(
      std::size_t page_idx, const fz_point &pt, enum pdf_annot_type type, const sf::Color &color
  );
  bool removeAnnotationsInPage(std::size_t page_idx, const fz_point &pt);

private:
  std::array<std::mutex, FZ_LOCK_MAX> mutexes_;
  fz_locks_context locks_;

  std::string filepath_;

  std::vector<OutlineEntry> outline_;
  std::vector<pdf::PdfPage> pages_;

  std::size_t page_with_max_width_{};
  std::size_t page_count_{};

  fz_context *ctx_{nullptr};
  fz_document *doc_{nullptr};

  bool is_edited_{false};
  bool requires_password_{false};
};

} // namespace pdf
