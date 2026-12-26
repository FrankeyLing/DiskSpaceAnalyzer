#pragma once

#include "Scanner.h"

#include <gtk/gtk.h>
#include <unordered_map>

namespace dsa {

std::string display(const std::string& bytes);
std::string sizeText(uint64_t bytes);
const char* typeText(const Item& item);
std::string modifiedText(const Item& item);

struct Totals {
    uint64_t allocated = 0, apparent = 0, errors = 0, mounts = 0;
    size_t folders = 0, completed = 0;
    void add(const Item& item);
};

// Only the main thread touches the model. GtkListStore iterators and the
// addresses of unordered_map elements survive insertion and reordering.
class Listing {
public:
    Listing();
    ~Listing();
    Listing(const Listing&) = delete;
    Listing& operator=(const Listing&) = delete;
    GtkWidget* view;
    Totals total;
    size_t count() const { return rows.size(); }
    void clear();
    void update(Item item);
    void finish();
    std::vector<Item> selected() const;
    const Item& at(GtkTreePath* path) const;

private:
    struct Row {
        Item item;
        GtkTreeIter iter;
        std::string label, sortKey;
    };
    enum Column { Name, Disk, Share, Apparent, Type, Modified, Icon };
    GtkListStore* model;
    std::unordered_map<std::string, Row> rows;
    int previousSort = Disk;
    GtkSortType previousOrder = GTK_SORT_DESCENDING;
    static Row& get(GtkTreeModel*, GtkTreeIter*);
    static int compare(GtkTreeModel*, GtkTreeIter*, GtkTreeIter*, gpointer);
    static void render(GtkTreeViewColumn*, GtkCellRenderer*, GtkTreeModel*, GtkTreeIter*, gpointer);
};

} // namespace dsa
