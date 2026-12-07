#include "app.h"

#include "core/global_marks.h"
#include "ui/document_view.h"
#include "utils/constants.h"
#include "utils/filesystem.h"
#include "utils/general.h"
#include <clip.h>

namespace fs = std::filesystem;

namespace {

std::string normalize(const std::string &s) {
  const auto begin = s.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos)
    return "";
  const auto end = s.find_last_not_of(" \t\r\n");
  std::string out = s.substr(begin, end - begin + 1);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

} // namespace

ViPDF::ViPDF()
    : asset_dir_(utils::assetDir()), state_dir_(prepareState(asset_dir_)),
      font_library_(
          {(asset_dir_ / utils::FONT_REGULAR).c_str(),
           (asset_dir_ / utils::FONT_BOLD).c_str(),
           (asset_dir_ / utils::FONT_ITALIC).c_str(),
           (asset_dir_ / utils::FONT_EMOJI).c_str(),
           (asset_dir_ / utils::FONT_CJK).c_str()}
      ),
      config_reader_(utils::configPath()),
      cmd_history_(utils::ensureParent(state_dir_ / utils::CMD_HISTORY), config_reader_.getConfig().cmd_history_count),
      search_history_(
          utils::ensureParent(state_dir_ / utils::SEARCH_HISTORY),
          config_reader_.getConfig().search_history_count
      ),
      file_history_(
          utils::ensureParent(state_dir_ / utils::RECENT_FILES),
          config_reader_.getConfig().file_history_count
      ),
      database_(utils::ensureParent(state_dir_ / utils::BOOKMARKS_DB)),
      bookmark_manager_(database_), global_marks_(database_),
      cmd_loader_(utils::ensureParent(asset_dir_ / utils::DEFAULT_COMMANDS)),
      cmd_processor_(event_bus_, cmd_loader_, cmd_history_),
      cmd_autocomplete_(cmd_loader_, file_history_, bookmark_manager_, global_marks_), document_(),
      renderer_(
          document_.cloneContext(),
          config_reader_.getConfig().recolor_dark,
          config_reader_.getConfig().recolor_light
      ),
      render_scheduler_(document_, renderer_, config_reader_.getConfig()), portal_(),
      link_opener_(portal_), file_printer_(portal_),
      password_dialog_textbox_(font_library_, glyph_atlas_, utils::TEXT_SIZE, ""),
      external_link_textbox_(font_library_, glyph_atlas_, utils::TEXT_SIZE, ""),
      cmdline_textbox_(font_library_, glyph_atlas_, utils::TEXT_SIZE, ""),
      cmdline_completions_(font_library_, glyph_atlas_),
      context_menu_(font_library_.getSfFont(graphics::FontType::Regular), event_bus_, config_reader_.getConfig()),
      external_link_dialog_(
          font_library_,
          event_bus_,
          external_link_textbox_,
          config_reader_.getConfig(),
          {
              .focus = ui::UIElements::ExternalLinkDialog,
              .title = "Warning! External Link",
              .title_bold = true,
              .message_prefix = "Do you want to visit: ",
              .message_suffix = "? [Y/n]",
              .payload_event = core::Events::Dialog::OpenExternalLink,
              .onSubmit =
                  [](const std::string &input) {
                    const auto a = normalize(input);
                    if (a == "y" || a == "yes")
                      return ui::InputDialog::Outcome::Accept;
                    if (a == "n" || a == "no")
                      return ui::InputDialog::Outcome::Dismiss;
                    return ui::InputDialog::Outcome::Retry;
                  },
              .onAccept =
                  [](core::EventBus &bus, const std::string &, const std::string &url) {
                    bus.emit(core::Events::DBus::OpenLink, url);
                  },
          }
      ),
      password_dialog_(
          font_library_,
          event_bus_,
          password_dialog_textbox_,
          config_reader_.getConfig(),
          {
              .focus = ui::UIElements::PasswordDialog,
              .title = "Enter password:",
              .mask = true,
              .onAccept =
                  [](core::EventBus &bus, const std::string &input, const std::string &) {
                    bus.emit(core::Events::Dialog::SubmitPassword, input);
                  },
              .onCancel =
                  [](core::EventBus &bus) { bus.emit(core::Events::Cmd::CloseDocument, true); },
          }
      ),
      cmdline_(
          font_library_.getSfFont(graphics::FontType::Regular),
          event_bus_,
          cmd_processor_,
          cmd_autocomplete_,
          cmd_history_,
          search_history_,
          cmdline_textbox_,
          cmdline_completions_,
          config_reader_.getConfig()
      ),
      document_view_(
          document_,
          file_history_,
          bookmark_manager_,
          global_marks_,
          render_scheduler_,
          event_bus_,
          config_reader_.getConfig()
      ),
      statusbar_(font_library_, glyph_atlas_, event_bus_, config_reader_.getConfig()),
      notifications_(font_library_, glyph_atlas_, event_bus_, config_reader_.getConfig()),
      hand_cursor_(sf::Cursor::Type::Hand), arrow_cursor_(sf::Cursor::Type::Arrow),
      text_cursor_(sf::Cursor::Type::Text) {
  file_history_.setSaveUnique(true);

  initUI();
  registerEvents();
}

void ViPDF::markActive() {
  activity_clock_.restart();
}

bool ViPDF::needsContinuousFrames() const {
  return activity_clock_.getElapsedTime() < ACTIVE_GRACE_MS_;
}

void ViPDF::run() {
  while (window_.isOpen()) {
    const bool busy = needsContinuousFrames();
    processEvents(busy ? sf::Time::Zero : IDLE_WAIT_MS_);

    if (!window_.isOpen())
      break;

    if (pending_open_) {
      markActive();
      document_view_.onOpenDocument(*pending_open_);
      pending_open_.reset();
    }

    if (document_.needsAuth() && focus_ != ui::UIElements::PasswordDialog)
      event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::PasswordDialog);

    event_bus_.update();
    document_view_.update();
    cmdline_.update();
    statusbar_.update();
    notifications_.update();
    password_dialog_.update();
    external_link_dialog_.update();
    context_menu_.update();

    bool dirty = force_redraw_;
    force_redraw_ = false;
    dirty |= document_view_.getAndConsumeDrawFlag();
    dirty |= cmdline_.getAndConsumeDrawFlag();
    dirty |= statusbar_.getAndConsumeDrawFlag();
    dirty |= notifications_.getAndConsumeDrawFlag();
    dirty |= password_dialog_.getAndConsumeDrawFlag();
    dirty |= external_link_dialog_.getAndConsumeDrawFlag();
    dirty |= context_menu_.getAndConsumeDrawFlag();

    if (!dirty) {
      if (busy)
        sf::sleep(BUSY_SLEEP_MS_);
      continue;
    }

    window_.clear(app_bg_color_);
    window_.setView(view_);

    document_view_.draw(window_);
    cmdline_.draw(window_);
    statusbar_.draw(window_);
    notifications_.draw(window_);
    password_dialog_.draw(window_);
    external_link_dialog_.draw(window_);
    context_menu_.draw(window_);

    window_.display();
  }
}

void ViPDF::openDocument(std::string path) {
  pending_open_ = path;
  markActive();
}

void ViPDF::registerEvents() {
  event_bus_.subscribe<bool>(core::Events::Cmd::ClearFiles, [this](bool) {
    file_history_.clear();
  });
  event_bus_.subscribe<bool>(core::Events::Cmd::ClearSearch, [this](bool) {
    search_history_.clear();
  });
  event_bus_.subscribe<bool>(core::Events::Cmd::ClearCmds, [this](bool) { cmd_history_.clear(); });

  event_bus_.subscribe<bool>(core::Events::Cmd::Quit, [this](bool close) {
    render_scheduler_.quiesce();
    render_scheduler_.clearCache();
    renderer_.clearCache();
    document_.closeDocument();
    window_.close();
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::Cmd::Write, [this](const std::string &filepath) {
    if (!document_.isOpen()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document currently open"));
      return;
    }
    if (!document_.hasChanges())
      return;
    event_bus_.emit(core::Events::UI::SetPdfEditMark, false);

    try {
      if (filepath == "%") {
        document_.saveChanges();
        event_bus_
            .emit(core::Events::UI::SetNotifMsg, std::string("Document saved in path: ") + document_.getFilePath());
      } else {
        document_.saveChanges(filepath);
        event_bus_
            .emit(core::Events::UI::SetNotifMsg, std::string("Document saved in path: ") + filepath);
      }
    } catch (const std::runtime_error &e) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string(e.what()));
    }
  });

  event_bus_.subscribe<ui::CursorType>(core::Events::UI::SetCurosrType, [this](ui::CursorType type) {
    if (type == ui::CursorType::Arrow)
      window_.setMouseCursor(arrow_cursor_);
    else if (type == ui::CursorType::Text)
      window_.setMouseCursor(text_cursor_);
    else if (type == ui::CursorType::Hand)
      window_.setMouseCursor(hand_cursor_);
  });

  event_bus_.subscribe<ui::UIElements>(core::Events::UI::SetFocus, [this](ui::UIElements focus) {
    focus_ = focus;
  });

  event_bus_.subscribe<bool>(core::Events::Cmd::PrintFile, [this](bool) {
    if (!document_.isOpen()) {
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("No document open to print"));
      return;
    }
    if (document_.needsAuth()) {
      event_bus_
          .emit(core::Events::UI::SetNotifMsg, std::string("Unlock the document before printing it"));
      return;
    }

    switch (file_printer_.printFile(document_.getFilePath())) {
    case dbus::FilePrinter::PrintStatus::Started:
      break;
    case dbus::FilePrinter::PrintStatus::Busy:
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("A print is already in progress"));
      break;
    case dbus::FilePrinter::PrintStatus::Unavailable:
      event_bus_.emit(core::Events::UI::SetNotifMsg, std::string("File printing is not available"));
      break;
    }
  });

  event_bus_.subscribe<
      const std::string &>(core::Events::DBus::OpenLink, [this](const std::string &url) {
    if (link_opener_.openLink(url))
      return;

    clip::set_text(url);
    event_bus_
        .emit(core::Events::UI::SetNotifMsg, std::string("External link url copied to clipboard"));
  });
}

fs::path ViPDF::prepareState(const fs::path &assets) {
  fs::path dir = utils::stateDir();
  std::error_code ec;
  fs::create_directories(dir, ec);
  return dir;
}

void ViPDF::initUI() {
  sf::ContextSettings settings;
  settings.antiAliasingLevel = 8;

  window_ = sf::
      RenderWindow(sf::VideoMode({RES_X_, RES_Y_}), "Vim PDF Reader", (sf::Style::Resize + sf::Style::Close), sf::State::Windowed, settings);
  focus_ = ui::UIElements::PdfView;

  window_.setFramerateLimit(FPS_);
  window_.setKeyRepeatEnabled(true);
  app_bg_color_ = utils::hexToRGB(config_reader_.getConfig().app_background_color);

  view_ = window_.getDefaultView();

  cmdline_.onResize(view_.getSize());
  statusbar_.onResize(view_.getSize());
  document_view_.onResize(view_.getSize());
  password_dialog_.onResize(view_.getSize());
  external_link_dialog_.onResize(view_.getSize());
  context_menu_.onResize(view_.getSize());
  window_.setMouseCursor(arrow_cursor_);
}

bool ViPDF::processEvents(sf::Time wait) {
  bool any = false;
  while (const auto event = window_.pollEvent()) {
    any = true;
    handleEvent(*event);
  }

  if (any)
    markActive();
  else if (wait > sf::Time::Zero)
    sf::sleep(wait);

  return any;
}

void ViPDF::handleEvent(const sf::Event &event) {
  if (event.is<sf::Event::Closed>())
    window_.close();

  if (event.is<sf::Event::FocusGained>())
    force_redraw_ = true;

  if (event.is<sf::Event::Resized>()) {
    force_redraw_ = true;
    auto window_size = window_.getSize();
    view_.setSize({(float)window_size.x, (float)window_size.y});
    auto view_size = view_.getSize();
    view_.setCenter({view_size.x / 2, view_size.y / 2});

    password_dialog_.onResize(view_.getSize());
    cmdline_.onResize(view_.getSize());
    statusbar_.onResize(view_.getSize());
    document_view_.onResize(view_.getSize());
    notifications_.onResize(view_.getSize());
    external_link_dialog_.onResize(view_.getSize());
    context_menu_.onResize(view_.getSize());
  }

  if (focus_ == ui::UIElements::PdfView) {
    if (const auto *key = event.getIf<sf::Event::KeyPressed>()) {
      if (key->code == sf::Keyboard::Key::Semicolon && key->shift &&
          focus_ != ui::UIElements::Cmdline) {
        event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::Cmdline);
        cmdline_.setMode(ui::Cmdline::Mode::Cmd);
      }
      if (key->code == sf::Keyboard::Key::Slash && focus_ != ui::UIElements::Cmdline) {
        event_bus_.emit(core::Events::UI::SetFocus, ui::UIElements::Cmdline);
        cmdline_.setMode(ui::Cmdline::Mode::Search);
      }
    }
  }

  cmdline_.handleEvent(event);
  statusbar_.handleEvent(event);
  document_view_.handleEvent(event);
  notifications_.handleEvent(event);
  password_dialog_.handleEvent(event);
  external_link_dialog_.handleEvent(event);
  context_menu_.handleEvent(event);
}
