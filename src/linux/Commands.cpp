#include "Window.h"
#include "FileOps.h"

#include <algorithm>
#include <filesystem>

namespace dsa {

std::string Selection::path(size_t index) const {
    if (items.empty()) return directory;
    return (std::filesystem::path(directory) / items[index].name).native();
}

std::string Selection::lines(bool namesOnly) const {
    std::string text;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) text += '\n';
        const auto& name = items[i].name;
        if (!namesOnly) text += addressText(path(i));
        else if (g_utf8_validate(name.c_str(), -1, nullptr) &&
                 name.find_first_of("\r\n\t") == std::string::npos) text += name;
        else text += display(name);
    }
    return text;
}

static void menuEntry(GtkWidget* menu, const char* label, Action action) {
    auto* entry = gtk_menu_item_new_with_label(label);
    onClick(entry, std::move(action), "activate");
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), entry);
}

static void popup(GtkWidget* menu, GtkWidget* owner, GdkEvent* event) {
    gtk_menu_attach_to_widget(GTK_MENU(menu), owner, nullptr);
    g_signal_connect_swapped(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), menu);
    gtk_widget_show_all(menu);
    if (event) gtk_menu_popup_at_pointer(GTK_MENU(menu), event);
    else gtk_menu_popup_at_widget(GTK_MENU(menu), owner, GDK_GRAVITY_CENTER, GDK_GRAVITY_CENTER, nullptr);
}

void Tab::tabMenu(GdkEvent* event) {
    auto* menu = gtk_menu_new();
    menuEntry(menu, "New Tab", [this] { window.add(directory); });
    menuEntry(menu, "Open in New Window", [this] { window.execute(Command::NewWindow, {directory, {}}); });
    menuEntry(menu, "Close Other Tabs", [this] {
        for (size_t i = window.tabs.size(); i-- > 0;)
            if (auto* t = window.tabs[i].get(); t != this) window.close(t);
    });
    menuEntry(menu, "Close Tab", [this] { window.close(this); });
    popup(menu, label, event);
}

void Tab::itemMenu(GdkEvent* event) {
    auto* menu = gtk_menu_new();
    auto snapshot = std::make_shared<Selection>(Selection{directory, list.selected()});
    const auto& items = snapshot->items;
    auto add = [&](const char* text, Command cmd) {
        menuEntry(menu, text, [this, snapshot, cmd] { window.execute(cmd, *snapshot); });
    };
    bool folder = items.empty() || (items.size() == 1 && items.front().kind == Kind::Directory);
    if (items.size() == 1 && items.front().ino && items.front().kind != Kind::Other)
        add("Open", Command::Open);
    if (folder) {
        add("Open in New Tab", Command::NewTab);
        add("Open in New Window", Command::NewWindow);
        add("Open in Terminal", Command::Terminal);
    }
    if (items.size() <= 1) add("Show in File Manager", Command::Show);
    if (items.empty()) menuEntry(menu, "Refresh", [this] { navigate(directory); });
    else {
        if (items.size() == 1) add("Rename…", Command::Rename);
        add("Copy Path", Command::CopyPaths);
        add("Copy Name", Command::CopyNames);
        add("Properties", Command::Properties);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        add("Move to Trash", Command::Trash);
        add("Delete Permanently…", Command::Delete);
    }
    popup(menu, list.view, event);
}

static GtkWidget* dialog(GtkWidget* owner, GtkMessageType type, const char* title,
                         const std::string& text) {
    auto* box = gtk_message_dialog_new(GTK_WINDOW(owner), GTK_DIALOG_MODAL, type, GTK_BUTTONS_NONE,
                                      "%s", title);
    gtk_window_set_title(GTK_WINDOW(box), title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(box), "%s", text.c_str());
    return box;
}

void Window::error(const std::string& message) {
    auto* box = dialog(widget, GTK_MESSAGE_ERROR, "Disk Space Analyzer", message);
    gtk_dialog_add_button(GTK_DIALOG(box), "Close", GTK_RESPONSE_CLOSE);
    gtk_dialog_run(GTK_DIALOG(box));
    gtk_widget_destroy(box);
}

static void properties(GtkWidget* window, const Selection& selection) {
    Totals total;
    for (const auto& item : selection.items) total.add(item);
    std::string info;
    if (selection.items.size() == 1) {
        auto& item = selection.items.front();
        info = display(selection.path()) + "\n" + typeText(item) + "    " + modifiedText(item);
        if (item.duplicate) info += "\nSpace already counted under a different name.";
    } else info = std::to_string(selection.items.size()) + " items in " + display(selection.directory);
    info += "\n\nOn disk: " + std::to_string(total.allocated) + " bytes";
    info += "\nApparent size: " + std::to_string(total.apparent) + " bytes";
    if (total.completed < selection.items.size()) info += "\nScan incomplete";
    if (total.errors) info += "\nRead errors: " + std::to_string(total.errors);
    if (total.mounts) info += "\nSkipped mounts: " + std::to_string(total.mounts);
    auto* box = dialog(window, GTK_MESSAGE_INFO, "Properties", info);
    gtk_dialog_add_button(GTK_DIALOG(box), "Close", GTK_RESPONSE_CLOSE);
    gtk_dialog_run(GTK_DIALOG(box));
    gtk_widget_destroy(box);
}

static void onMain(Action action) {
    g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer p) -> gboolean {
        (*static_cast<Action*>(p))();
        return G_SOURCE_REMOVE;
    }, new Action(std::move(action)), [](gpointer p) { delete static_cast<Action*>(p); });
}

// Prefer the desktop's standard reveal operation. A file manager without
// FileManager1 support can still open the containing folder.
static bool reveal(const char* uri) {
    auto* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!bus) return false;
    const char* files[] = {uri, nullptr};
    auto* reply = g_dbus_connection_call_sync(bus, "org.freedesktop.FileManager1",
        "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems",
        g_variant_new("(^ass)", files, ""), nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr);
    g_object_unref(bus);
    if (!reply) return false;
    g_variant_unref(reply);
    return true;
}

static std::string launch(Command cmd, const std::string& path, const std::string& folder) {
    GError* error = nullptr;
    if (cmd == Command::NewWindow || cmd == Command::Terminal) {
        char* program = cmd == Command::NewWindow ? g_file_read_link("/proc/self/exe", &error)
                                                  : g_find_program_in_path("x-terminal-emulator");
        if (!program && !error) program = g_find_program_in_path("gnome-terminal");
        if (!program && !error) return "No terminal emulator found.";
        if (program) {
            char* args[] = {program, cmd == Command::NewWindow ? const_cast<char*>(path.c_str()) : nullptr, nullptr};
            g_spawn_async(cmd == Command::Terminal ? path.c_str() : nullptr, args, nullptr,
                          G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, &error);
            g_free(program);
        }
    } else {
        char* uri = g_filename_to_uri(path.c_str(), nullptr, &error);
        if (uri && cmd == Command::Show && path != folder) {
            bool shown = reveal(uri);
            g_free(uri);
            if (shown) return {};
            uri = g_filename_to_uri(folder.c_str(), nullptr, &error);
        }
        if (uri) g_app_info_launch_default_for_uri(uri, nullptr, &error);
        g_free(uri);
    }
    std::string message = error ? error->message : "";
    g_clear_error(&error);
    return message;
}

void Window::execute(Command cmd, const Selection& s) {
    switch (cmd) {
    case Command::Open:
        if (s.items.empty() || !s.items[0].ino || s.items[0].kind == Kind::Other) return;
        if (s.items[0].kind == Kind::Directory) return current()->navigate(s.path());
        [[fallthrough]];
    case Command::Show:
    case Command::Terminal:
    case Command::NewWindow:
        return background([this, cmd, path = s.path(), folder = s.directory] {
            auto message = launch(cmd, path, folder);
            if (!message.empty()) onMain([this, message] { error(message); });
        });
    case Command::NewTab: return add(s.path());
    default: break;
    }
    if (s.items.empty()) return;
    if (cmd == Command::CopyPaths || cmd == Command::CopyNames) {
        gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD),
                               s.lines(cmd == Command::CopyNames).c_str(), -1);
    } else if (cmd == Command::Properties) properties(widget, s);
    else change(cmd, s);
}

static bool confirmDelete(GtkWidget* window, const Selection& selection) {
    std::string question = "Permanently delete " + std::to_string(selection.items.size()) + " item(s)?";
    auto* box = dialog(window, GTK_MESSAGE_WARNING, question.c_str(),
                       "This cannot be undone. All contents of selected folders will be removed.");
    auto* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_widget_set_size_request(scroll, 460, 150);
    auto* paths = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(paths), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(paths), FALSE);
    std::string text;
    for (size_t i = 0; i < selection.items.size(); ++i) text += display(selection.path(i)) + "\n";
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(paths)), text.c_str(), -1);
    gtk_container_add(GTK_CONTAINER(scroll), paths);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(box))), scroll, TRUE, TRUE, 0);
    gtk_widget_show_all(scroll);
    auto* cancel = gtk_dialog_add_button(GTK_DIALOG(box), "Cancel", GTK_RESPONSE_CANCEL);
    auto* remove = gtk_dialog_add_button(GTK_DIALOG(box), "Delete Permanently", GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(remove), GTK_STYLE_CLASS_DESTRUCTIVE_ACTION);
    gtk_dialog_set_default_response(GTK_DIALOG(box), GTK_RESPONSE_CANCEL);
    gtk_widget_grab_focus(cancel);
    bool confirmed = gtk_dialog_run(GTK_DIALOG(box)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(box);
    return confirmed;
}

static std::string promptName(GtkWidget* window, const std::string& original) {
    auto* box = dialog(window, GTK_MESSAGE_QUESTION, "Rename", display(original));
    auto* input = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(input), TRUE);
    if (g_utf8_validate(original.c_str(), -1, nullptr)) gtk_entry_set_text(GTK_ENTRY(input), original.c_str());
    gtk_box_pack_start(GTK_BOX(gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(box))), input, FALSE, FALSE, 0);
    gtk_widget_show(input);
    gtk_dialog_add_button(GTK_DIALOG(box), "Cancel", GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(box), "Rename", GTK_RESPONSE_ACCEPT);
    gtk_dialog_set_default_response(GTK_DIALOG(box), GTK_RESPONSE_ACCEPT);
    gtk_widget_grab_focus(input);
    std::string value;
    if (gtk_dialog_run(GTK_DIALOG(box)) == GTK_RESPONSE_ACCEPT) value = gtk_entry_get_text(GTK_ENTRY(input));
    gtk_widget_destroy(box);
    return value;
}

void Window::change(Command cmd, const Selection& s) {
    if (changingFiles) return;
    for (const auto& item : s.items) {
        if (!item.ino || item.mountPoint) return error("Cannot modify a mount or an unreadable item.");
        if (cmd == Command::Delete && item.mounts)
            return error("A selected folder contains another mount. Its contents were left in place.");
    }
    std::string name;
    if (cmd == Command::Rename) {
        if (s.items.size() != 1) return;
        name = promptName(widget, s.items[0].name);
        if (name.empty() || name == s.items[0].name) return;
    }
    if (cmd == Command::Delete && !confirmDelete(widget, s)) return;
    changingFiles = true;
    gtk_label_set_text(GTK_LABEL(notice), cmd == Command::Rename ? "Renaming…" :
                       cmd == Command::Trash ? "Moving to Trash…" : "Deleting permanently…");
    gtk_widget_show(notice);
    // Keep processing events while a large tree is removed. The last
    // window stays alive until the worker reports its result.
    background([this, s, cmd, name] {
        std::string errors;
        std::vector<std::string> folders;
        size_t failed = 0;
        for (size_t i = 0; i < s.items.size(); ++i) {
            Target target{s.path(i), s.items[i].dev, s.items[i].ino};
            if (s.items[i].kind == Kind::Directory) folders.push_back(target.path);
            auto reason = cmd == Command::Rename ? renameTo(target, name) :
                          cmd == Command::Trash ? trash(target) : removePermanently(target);
            if (!reason.empty() && ++failed <= 5) errors += display(target.path) + "\n" + reason + "\n";
        }
        onMain([this, directory = s.directory, folders = std::move(folders), failed, errors] {
            changingFiles = false;
            gtk_widget_hide(notice);
            // Invalidate ancestor totals and any open view inside a changed folder.
            auto inside = [](const std::string& root, const std::string& path) {
                return path == root || root == "/" || path.rfind(root + "/", 0) == 0;
            };
            for (auto& t : tabs) {
                if (inside(t->directory, directory) ||
                    std::any_of(folders.begin(), folders.end(), [&](const auto& path) {
                        return inside(path, t->directory);
                    }))
                    t->navigate(t->directory);
            }
            if (failed) error(std::to_string(failed) + " operation(s) failed.\n\n" + errors);
        });
    });
}

} // namespace dsa
