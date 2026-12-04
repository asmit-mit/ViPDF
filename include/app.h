#pragma once

#include <SFML/Graphics.hpp>

#include <filesystem>
#include <optional>
#include <string>

#include "core/bookmark_manager.h"
#include "core/cmd_autocomplete.h"
#include "core/cmd_processor.h"
#include "core/config_reader.h"
#include "core/event_bus.h"
#include "core/global_marks.h"
#include "core/history_manager.h"
#include "core/render_scheduler.h"
#include "dbus/file_printer.h"
#include "dbus/link_opener.h"
#include "dbus/portal.h"
#include "graphics/font_library.h"
#include "graphics/glyph_atlas.h"
#include "ui/cmdline.h"
#include "ui/document_view.h"
#include "ui/input_dialog.h"
#include "ui/notifications.h"
#include "ui/statusbar.h"
#include "ui/ui_elements.h"

namespace fs = std::filesystem;

class App {
public:
  App();

  void run();
  void openDocument(std::string path);

private:
  void registerEvents();
  void initUI();

  bool processEvents(sf::Time wait);
  void handleEvent(const sf::Event &event);

  bool needsContinuousFrames() const;
  void markActive();

  static fs::path prepareState(const fs::path &assets);

private:
  fs::path asset_dir_;
  fs::path state_dir_;

  sf::RenderWindow window_;
  sf::View view_;
  sf::Font font_regular_;
  sf::Font font_bold_;
  sf::Font font_italic_;

  graphics::FontLibrary font_library_;
  graphics::GlyphAtlas glyph_atlas_;

  core::EventBus event_bus_;
  core::ConfigReader config_reader_;

  core::HistoryManager cmd_history_;
  core::HistoryManager search_history_;
  core::HistoryManager file_history_;

  core::Storage database_;
  core::BookmarkManager bookmark_manager_;
  core::GlobalMarks global_marks_;

  core::CmdLoader cmd_loader_;
  core::CmdProcessor cmd_processor_;
  core::CmdAutocomplete cmd_autocomplete_;

  pdf::PDFDocument document_;
  pdf::PDFRenderer renderer_;
  core::RenderScheduler render_scheduler_;

  dbus::Portal portal_;
  dbus::LinkOpener link_opener_;
  dbus::FilePrinter file_printer_;

  ui::Textbox password_dialog_textbox_;
  ui::Textbox external_link_textbox_;
  ui::Textbox cmdline_textbox_;
  ui::Completions cmdline_completions_;

  ui::InputDialog external_link_dialog_;
  ui::InputDialog password_dialog_;
  ui::Cmdline cmdline_;
  ui::DocumentView document_view_;
  ui::Statusbar statusbar_;
  ui::Notifications notifications_;
  ui::UIElements focus_;

  sf::Color app_bg_color_;
  sf::Cursor hand_cursor_;
  sf::Cursor arrow_cursor_;
  sf::Cursor text_cursor_;

  std::optional<std::string> pending_open_;

  bool force_redraw_{true};
  sf::Clock activity_clock_;

  static constexpr sf::Time ACTIVE_GRACE_MS_{sf::milliseconds(300)};
  static constexpr sf::Time IDLE_WAIT_MS_{sf::milliseconds(30)};
  static constexpr sf::Time BUSY_SLEEP_MS_{sf::milliseconds(4)};

  static constexpr unsigned int RES_X_{640};
  static constexpr unsigned int RES_Y_{480};
  static constexpr unsigned int FPS_{60};
};
