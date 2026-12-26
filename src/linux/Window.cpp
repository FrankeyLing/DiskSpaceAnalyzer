#include "Window.h"

#include <algorithm>
#include <cerrno>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <mutex>

namespace dsa {
namespace fs = std::filesystem;

void background(Action action) {
    // GTask uses GLib's worker pool. No worker owns a GTK widget.
    auto* task = g_task_new(nullptr, nullptr, nullptr, nullptr);
    g_task_set_task_data(task, new Action(std::move(action)),
                         [](gpointer p) { delete static_cast<Action*>(p); });
    g_task_run_in_thread(task, [](GTask* t, gpointer, gpointer data, GCancellable*) {
        (*static_cast<Action*>(data))();
        g_task_return_boolean(t, TRUE);
    });
    g_object_unref(task);
}

void onClick(GtkWidget* button, Action action, const char* signal) {
    g_signal_connect_data(button, signal, G_CALLBACK(+[](GtkWidget*, gpointer data) {
        // The action may destroy its own widget.
        Action invoke = *static_cast<Action*>(data);
        invoke();
    }), new Action(std::move(action)), [](gpointer p, GClosure*) {
        delete static_cast<Action*>(p);
    }, G_CONNECT_DEFAULT);
}

static GtkWidget* button(const char* icon, const char* help, Action action) {
    auto* b = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(b, help);
    onClick(b, std::move(action));
    return b;
}

std::string addressText(const std::string& path) {
    if (g_utf8_validate(path.c_str(), -1, nullptr) && path.find_first_of("\r\n\t") == std::string::npos)
        return path;
    char* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
    std::string result = uri ? uri : display(path);
    g_free(uri);
    return result;
}

struct ScanJob {
    std::atomic<bool> cancelled{false};
    std::mutex lock;
    std::condition_variable space;
    std::deque<std::vector<Item>> batches;
    std::string resolved, error;
    bool done = false;

    void stop() {
        std::lock_guard guard(lock);
        cancelled = true;
        space.notify_one();
    }

    void run(const std::string& requested) {
        if (cancelled) return;
        char* path = realpath(requested.c_str(), nullptr);
        if (!path) {
            int code = errno;
            std::lock_guard guard(lock);
            error = g_strerror(code);
            done = true;
            return;
        }
        std::string root(path);
        free(path);
        {
            std::lock_guard guard(lock);
            resolved = root;
        }
        auto result = scan(root, cancelled, [this](std::vector<Item> batch) {
            // Bound the backlog even when a directory has millions of names.
            std::unique_lock guard(lock);
            space.wait(guard, [this] { return cancelled || batches.size() < 12; });
            if (!cancelled) batches.push_back(std::move(batch));
        });
        std::lock_guard guard(lock);
        error = std::move(result.error);
        done = true;
    }
};

static gboolean switchByWheel(GtkWidget*, GdkEventScroll* event, Window* window) {
    if (!(event->state & GDK_CONTROL_MASK)) return FALSE;
    int count = gtk_notebook_get_n_pages(window->book);
    if (!count || gdk_event_is_scroll_stop_event(reinterpret_cast<GdkEvent*>(event))) return FALSE;
    int delta = event->direction == GDK_SCROLL_UP || event->delta_y < 0 ? -1 : 1;
    int page = gtk_notebook_get_current_page(window->book);
    gtk_notebook_set_current_page(window->book, (page + delta + count) % count);
    return TRUE;
}

Tab::Tab(Window& w) : window(w) {
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g_object_set_data(G_OBJECT(page), "tab", this);
    auto* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    g_signal_connect(scroll, "scroll-event", G_CALLBACK(switchByWheel), &window);
    g_signal_connect(list.view, "scroll-event", G_CALLBACK(switchByWheel), &window);
    gtk_container_add(GTK_CONTAINER(scroll), list.view);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);

    auto* bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(bottom), 9);
    status = gtk_label_new("");
    summary = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(status), 0);
    gtk_label_set_ellipsize(GTK_LABEL(status), PANGO_ELLIPSIZE_END);
    stop = button("process-stop-symbolic", "Stop scanning", [this] {
        cancel();
        list.finish();
        message = "Stopped — partial results";
        updateStatus();
    });
    gtk_button_set_relief(GTK_BUTTON(stop), GTK_RELIEF_NONE);
    gtk_box_pack_start(GTK_BOX(bottom), stop, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bottom), status, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(bottom), summary, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(page), bottom, FALSE, FALSE, 0);

    label = gtk_event_box_new();
    auto* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_add(GTK_CONTAINER(label), row);
    title = gtk_label_new("");
    gtk_label_set_width_chars(GTK_LABEL(title), 14);
    gtk_label_set_max_width_chars(GTK_LABEL(title), 25);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_MIDDLE);
    spinner = gtk_spinner_new();
    auto* close = button("window-close-symbolic", "Close tab (Ctrl+W)", [this] { window.close(this); });
    gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
    gtk_box_pack_start(GTK_BOX(row), spinner, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 6);
    gtk_box_pack_end(GTK_BOX(row), close, FALSE, FALSE, 0);
    gtk_widget_show_all(page);
    gtk_widget_show_all(label);

    g_signal_connect(label, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* event, Tab* t) -> gboolean {
        if (event->button == 2) t->window.close(t);
        else if (event->button == 3) t->tabMenu(reinterpret_cast<GdkEvent*>(event));
        else return FALSE;
        return TRUE;
    }), this);
    g_signal_connect(list.view, "row-activated", G_CALLBACK(+[](GtkTreeView*, GtkTreePath* path,
                                                               GtkTreeViewColumn*, Tab* t) {
        t->window.execute(Command::Open, {t->directory, {t->list.at(path)}});
    }), this);
    g_signal_connect(list.view, "button-press-event", G_CALLBACK(+[](GtkTreeView* tree, GdkEventButton* e, Tab* t) -> gboolean {
        if (e->button != 3 || e->type != GDK_BUTTON_PRESS) return FALSE;
        GtkTreePath* path = nullptr;
        auto* selection = gtk_tree_view_get_selection(tree);
        if (gtk_tree_view_get_path_at_pos(tree, e->x, e->y, &path, nullptr, nullptr, nullptr)) {
            if (!gtk_tree_selection_path_is_selected(selection, path))
                gtk_tree_view_set_cursor(tree, path, nullptr, FALSE);
            gtk_tree_path_free(path);
        } else {
            gtk_tree_selection_unselect_all(selection);
        }
        gtk_widget_grab_focus(GTK_WIDGET(tree));
        t->itemMenu(reinterpret_cast<GdkEvent*>(e));
        return TRUE;
    }), this);
    g_signal_connect(list.view, "popup-menu", G_CALLBACK(+[](GtkWidget*, Tab* t) -> gboolean {
        t->itemMenu(nullptr);
        return TRUE;
    }), this);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(list.view)), "changed",
        G_CALLBACK(+[](GtkTreeSelection*, Tab* t) { t->updateStatus(); }), this);
}

Tab::~Tab() {
    if (job) job->stop();
    if (timer) g_source_remove(timer);
}

void Tab::cancel() {
    if (timer) g_source_remove(timer);
    timer = 0;
    if (job) job->stop();
    job.reset();
    gtk_spinner_stop(GTK_SPINNER(spinner));
    gtk_widget_hide(spinner);
    gtk_widget_hide(stop);
}

void Tab::setPath(const std::string& path) {
    bool editing = window.current() == this && gtk_widget_has_focus(window.address) &&
                   gtk_entry_get_text(GTK_ENTRY(window.address)) != addressText(directory);
    directory = path;
    auto name = fs::path(path).filename().native();
    gtk_label_set_text(GTK_LABEL(title), display(name.empty() ? path : name).c_str());
    gtk_widget_set_tooltip_text(label, display(path).c_str());
    if (window.current() == this) window.location(this, editing);
}

void Tab::navigate(const std::string& path) {
    std::string requested = path;
    cancel();
    message.clear();
    list.clear();
    setPath(requested);
    gtk_widget_show(spinner);
    gtk_spinner_start(GTK_SPINNER(spinner));
    gtk_widget_show(stop);
    job = std::make_shared<ScanJob>();
    background([work = job, requested] { work->run(requested); });
    timer = g_timeout_add(30, [](gpointer p) -> gboolean { return static_cast<Tab*>(p)->tick(); }, this);
    updateStatus();
}

bool Tab::tick() {
    // Drain a bounded number per frame. A closed tab simply drops its job,
    // so even late results cannot be delivered to a replacement view.
    std::vector<std::vector<Item>> ready;
    std::string resolved;
    bool finished;
    {
        std::lock_guard guard(job->lock);
        resolved.swap(job->resolved);
        while (!job->batches.empty() && ready.size() < 6) {
            ready.push_back(std::move(job->batches.front()));
            job->batches.pop_front();
        }
        finished = job->done && job->batches.empty();
        if (finished) message = job->error;
    }
    job->space.notify_one();
    if (!resolved.empty() && resolved != directory) setPath(resolved);
    for (auto& batch : ready)
        for (auto& item : batch) list.update(std::move(item));
    if (finished) {
        timer = 0;
        cancel();
        list.finish();
    }
    if (!ready.empty()) gtk_widget_queue_draw(list.view);
    if (!ready.empty() || finished) updateStatus();
    return !finished;
}

void Tab::updateStatus() {
    using std::to_string;
    const auto& totals = list.total;
    std::string text = message;
    if (job) text = "Scanning " + to_string(totals.completed) + " / " + to_string(list.count());
    if (text.empty()) text = to_string(totals.folders) + " folders  ·  " +
        to_string(list.count() - totals.folders) + " files";
    if (totals.errors) text += "  ·  " + to_string(totals.errors) + " read errors";
    if (totals.mounts) text += "  ·  " + to_string(totals.mounts) + " mounts skipped";
    gtk_label_set_text(GTK_LABEL(status), text.c_str());
    gtk_widget_set_tooltip_text(status, text.c_str());
    int count = gtk_tree_selection_count_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(list.view)));
    std::string sizes = count ? to_string(count) + " selected    Total: " : "";
    sizes += sizeText(totals.allocated) + " on disk    " + sizeText(totals.apparent) + " apparent";
    gtk_label_set_text(GTK_LABEL(summary), sizes.c_str());
}

Tab* Window::current() {
    auto* page = gtk_notebook_get_nth_page(book, gtk_notebook_get_current_page(book));
    return page ? static_cast<Tab*>(g_object_get_data(G_OBJECT(page), "tab")) : nullptr;
}

void Window::location(Tab* tab, bool keepEntry) {
    if (!keepEntry) gtk_entry_set_text(GTK_ENTRY(address), addressText(tab->directory).c_str());
    gtk_widget_set_sensitive(up, tab->directory != "/");
    auto title = display(tab->directory) + " — Disk Space Analyzer";
    gtk_window_set_title(GTK_WINDOW(widget), title.c_str());
}

void Window::add(const std::string& path) {
    tabs.push_back(std::make_unique<Tab>(*this));
    Tab* tab = tabs.back().get();
    tab->navigate(path);
    int number = gtk_notebook_append_page(book, tab->page, tab->label);
    gtk_notebook_set_current_page(book, number);
    gtk_widget_grab_focus(tab->list.view);
}

void Window::close(Tab* tab) {
    if (tabs.size() == 1) {
        gtk_window_close(GTK_WINDOW(widget));
        return;
    }
    gtk_notebook_remove_page(book, gtk_notebook_page_num(book, tab->page));
    tabs.erase(std::find_if(tabs.begin(), tabs.end(), [tab](const auto& t) { return t.get() == tab; }));
}

void Window::browse() {
    auto* dialog = gtk_file_chooser_native_new("Select a folder", GTK_WINDOW(widget),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Open", "Cancel");
    auto* chooser = GTK_FILE_CHOOSER(dialog);
    gtk_file_chooser_set_local_only(chooser, TRUE);
    gtk_file_chooser_set_current_folder(chooser, current()->directory.c_str());
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        if (char* folder = gtk_file_chooser_get_filename(chooser)) {
            current()->navigate(folder);
            g_free(folder);
        }
    }
    g_object_unref(dialog);
}

bool Window::key(GdkEventKey* e) {
    Tab* t = current();
    if (!t) return false;
    auto code = gdk_keyval_to_lower(e->keyval);
    bool ctrl = e->state & GDK_CONTROL_MASK;
    bool shift = e->state & GDK_SHIFT_MASK;
    bool alt = e->state & GDK_MOD1_MASK;
    bool editing = gtk_window_get_focus(GTK_WINDOW(widget)) == address;
    if (ctrl && code == GDK_KEY_t) add(t->directory);
    else if (ctrl && code == GDK_KEY_w) close(t);
    else if (ctrl && (code == GDK_KEY_Tab || code == GDK_KEY_ISO_Left_Tab)) {
        int count = gtk_notebook_get_n_pages(book);
        gtk_notebook_set_current_page(book, (gtk_notebook_get_current_page(book) + (shift ? -1 : 1) + count) % count);
    } else if (ctrl && code >= GDK_KEY_1 && code <= GDK_KEY_9)
        gtk_notebook_set_current_page(book, code - GDK_KEY_1);
    else if (ctrl && code == GDK_KEY_l) {
        gtk_widget_grab_focus(address);
        gtk_editable_select_region(GTK_EDITABLE(address), 0, -1);
    } else if (code == GDK_KEY_F5 || (ctrl && code == GDK_KEY_r)) t->navigate(t->directory);
    else if ((alt && code == GDK_KEY_Up) || (!editing && code == GDK_KEY_BackSpace))
        t->navigate(fs::path(t->directory).parent_path().native());
    else if (code == GDK_KEY_Escape && editing) {
        location(t);
        gtk_widget_grab_focus(t->list.view);
    } else if (gtk_window_get_focus(GTK_WINDOW(widget)) == t->list.view) {
        Command cmd;
        if (code == GDK_KEY_Delete || code == GDK_KEY_KP_Delete) cmd = shift ? Command::Delete : Command::Trash;
        else if (code == GDK_KEY_F2) cmd = Command::Rename;
        else if (ctrl && code == GDK_KEY_c) cmd = Command::CopyPaths;
        else if (alt && code == GDK_KEY_Return) cmd = Command::Properties;
        else return false;
        execute(cmd, {t->directory, t->list.selected()});
    } else return false;
    return true;
}

Window::Window(const std::string& path) {
    widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(widget), 1040, 640);
    gtk_window_set_icon_name(GTK_WINDOW(widget), "io.github.FrankeyLing.DiskSpaceAnalyzer");
    auto* header = GTK_HEADER_BAR(gtk_header_bar_new());
    gtk_header_bar_set_show_close_button(header, TRUE);
    gtk_window_set_titlebar(GTK_WINDOW(widget), GTK_WIDGET(header));
    up = button("go-up-symbolic", "Parent folder (Alt+Up)", [this] {
        current()->navigate(fs::path(current()->directory).parent_path().native());
    });
    gtk_header_bar_pack_start(header, up);
    gtk_header_bar_pack_start(header, button("view-refresh-symbolic", "Refresh (F5)", [this] {
        current()->navigate(current()->directory);
    }));
    address = gtk_entry_new();
    gtk_widget_set_hexpand(address, TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(address), 28);
    gtk_widget_set_tooltip_text(address, "Enter a local path (Ctrl+L)");
    gtk_header_bar_set_custom_title(header, address);
    onClick(address, [this] {
        std::string path = gtk_entry_get_text(GTK_ENTRY(address));
        if (path.empty()) return;
        if (path == "~" || path.rfind("~/", 0) == 0) path.replace(0, 1, g_get_home_dir());
        if (path.rfind("file://", 0) == 0) {
            char* host = nullptr;
            char* file = g_filename_from_uri(path.c_str(), &host, nullptr);
            bool local = !host || !*host || g_ascii_strcasecmp(host, "localhost") == 0;
            g_free(host);
            if (!file || !local) {
                g_free(file);
                return error("Enter a local folder path.");
            }
            path = file;
            g_free(file);
        }
        gtk_widget_grab_focus(current()->list.view);
        current()->navigate((fs::path(current()->directory) / path).native());
    }, "activate");
    gtk_header_bar_pack_end(header, button("tab-new-symbolic", "New tab (Ctrl+T)", [this] {
        add(current()->directory);
    }));
    gtk_header_bar_pack_end(header, button("folder-open-symbolic", "Browse for a folder", [this] { browse(); }));
    auto* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(widget), box);
    notice = gtk_label_new("");
    gtk_widget_set_margin_top(notice, 8);
    gtk_widget_set_margin_bottom(notice, 8);
    gtk_box_pack_start(GTK_BOX(box), notice, FALSE, FALSE, 0);
    book = GTK_NOTEBOOK(gtk_notebook_new());
    gtk_notebook_set_scrollable(book, TRUE);
    gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(book), TRUE, TRUE, 0);
    g_signal_connect(book, "switch-page", G_CALLBACK(+[](GtkNotebook*, GtkWidget* page, guint, Window* w) {
        auto* t = static_cast<Tab*>(g_object_get_data(G_OBJECT(page), "tab"));
        w->location(t);
        gtk_widget_grab_focus(t->list.view);
    }), this);
    g_signal_connect(widget, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, Window* w) -> gboolean {
        return w->key(e);
    }), this);
    gtk_widget_add_events(widget, GDK_SCROLL_MASK);
    g_signal_connect(widget, "scroll-event", G_CALLBACK(switchByWheel), this);
    g_signal_connect(widget, "delete-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, Window* w) -> gboolean {
        return w->changingFiles;
    }), this);
    g_signal_connect(widget, "destroy", G_CALLBACK(gtk_main_quit), nullptr);
    gtk_widget_show_all(box);
    gtk_widget_hide(notice);
    gtk_widget_show_all(GTK_WIDGET(header));
    add(path);
    gtk_widget_show(widget);
}

} // namespace dsa
