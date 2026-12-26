#pragma once

#include "Listing.h"

#include <functional>
#include <memory>

namespace dsa {

using Action = std::function<void()>;
void background(Action action);
void onClick(GtkWidget* button, Action action, const char* signal = "clicked");
std::string addressText(const std::string& path);

class Window;
struct ScanJob;

struct Tab {
    Window& window;
    Listing list;
    GtkWidget *page, *label, *title, *spinner, *status, *summary, *stop;
    std::string directory, message;
    std::shared_ptr<ScanJob> job;
    guint timer = 0;

    explicit Tab(Window& window);
    ~Tab();
    void navigate(const std::string& path);
    void cancel();
    void updateStatus();
    void itemMenu(GdkEvent* event);
    void tabMenu(GdkEvent* event);
private:
    bool tick();
    void setPath(const std::string& path);
};

// Commands capture complete rows and their directory before a popup or
// dialog starts its own event loop. A sort never changes the target.
struct Selection {
    std::string directory;
    std::vector<Item> items;
    std::string path(size_t index = 0) const;
    std::string lines(bool namesOnly) const;
};

enum class Command {
    Open, NewTab, NewWindow, Show, Terminal, CopyPaths, CopyNames,
    Properties, Rename, Trash, Delete
};

class Window {
public:
    GtkWidget *widget, *address, *up, *notice;
    GtkNotebook* book;
    std::vector<std::unique_ptr<Tab>> tabs;
    bool changingFiles = false;

    explicit Window(const std::string& path);
    Tab* current();
    void add(const std::string& path);
    void close(Tab* tab);
    void location(Tab* tab, bool keepEntry = false);
    void execute(Command action, const Selection& selection);
    void error(const std::string& message);
private:
    void browse();
    bool key(GdkEventKey* event);
    void change(Command action, const Selection& selection);
};

} // namespace dsa
