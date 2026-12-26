#include "Listing.h"

#include <cstdio>
#include <ctime>

namespace dsa {

std::string display(const std::string& bytes) {
    // Keep control characters and non-UTF-8 bytes distinguishable from the
    // corresponding escape sequences in otherwise ordinary filenames.
    std::string text;
    for (const char* p = bytes.c_str(); *p;) {
        auto c = static_cast<unsigned char>(*p);
        if (c == '\\') {
            text += "\\\\";
            ++p;
        } else if (c < 32 || c == 127 || (c >= 128 && g_utf8_get_char_validated(p, -1) >= gunichar(-2))) {
            char escaped[5];
            std::snprintf(escaped, sizeof escaped, "\\x%02X", c);
            text += escaped;
            ++p;
        } else {
            auto next = g_utf8_next_char(p);
            text.append(p, next - p);
            p = next;
        }
    }
    return text;
}

std::string sizeText(uint64_t bytes) {
    char* s = g_format_size_full(bytes, G_FORMAT_SIZE_IEC_UNITS);
    std::string result(s);
    g_free(s);
    return result;
}

const char* typeText(const Item& item) {
    if (item.mountPoint) return "Mount";
    if (item.duplicate) return "Hard link";
    if (item.kind == Kind::Directory) return "Folder";
    if (item.kind == Kind::File) return "File";
    if (item.kind == Kind::Symlink) return "Link";
    return item.ino ? "Special" : "Unknown";
}

std::string modifiedText(const Item& item) {
    std::time_t when = item.modified;
    std::tm tm{};
    char buf[40]{};
    if (item.ino && localtime_r(&when, &tm)) std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

void Totals::add(const Item& item) {
    allocated += item.allocated;
    apparent += item.apparent;
    errors += item.errors;
    mounts += item.mounts;
    folders += item.kind == Kind::Directory;
    completed += item.complete;
}

Listing::Row& Listing::get(GtkTreeModel* m, GtkTreeIter* iter) {
    Row* row;
    gtk_tree_model_get(m, iter, 0, &row, -1);
    return *row;
}

int Listing::compare(GtkTreeModel* m, GtkTreeIter* a, GtkTreeIter* b, gpointer data) {
    auto& left = get(m, a);
    auto& right = get(m, b);
    auto& x = left.item;
    auto& y = right.item;
    switch (GPOINTER_TO_INT(data)) {
    case Disk:
    case Share:
        if (x.allocated != y.allocated) return x.allocated < y.allocated ? -1 : 1;
        break;
    case Apparent:
        if (x.apparent != y.apparent) return x.apparent < y.apparent ? -1 : 1;
        break;
    case Type: {
        int result = g_strcmp0(typeText(x), typeText(y));
        if (result) return result;
        break;
    }
    case Modified:
        if (x.modified != y.modified) return x.modified < y.modified ? -1 : 1;
        break;
    }
    return left.sortKey.compare(right.sortKey);
}

void Listing::render(GtkTreeViewColumn*, GtkCellRenderer* cell, GtkTreeModel* m,
                     GtkTreeIter* iter, gpointer data) {
    auto& row = get(m, iter);
    auto& item = row.item;
    auto col = GPOINTER_TO_INT(data);
    std::string text;
    switch (col) {
    case Icon: {
        const char* icon = item.errors ? "dialog-warning-symbolic" :
            item.mountPoint ? "drive-harddisk-symbolic" :
            item.kind == Kind::Directory ? "folder" :
            item.kind == Kind::Symlink ? "emblem-symbolic-link" : "text-x-generic";
        g_object_set(cell, "icon-name", icon, nullptr);
        return;
    }
    case Name:
        text = row.label;
        break;
    case Disk:
    case Apparent:
        if (item.mountPoint || !item.ino) text = "—";
        else if (item.duplicate) text = "Counted";
        else {
            text = sizeText(col == Disk ? item.allocated : item.apparent);
            if (!item.complete) text += " …";
        }
        break;
    case Share: {
        auto* listing = static_cast<Listing*>(g_object_get_data(G_OBJECT(m), "listing"));
        uint64_t sum = listing->total.allocated;
        double percent = sum ? 100.0 * item.allocated / sum : 0;
        char label[32];
        std::snprintf(label, sizeof label, "%.1f%%", percent);
        g_object_set(cell, "value", int(percent + 0.5), "text", label, nullptr);
        return;
    }
    case Type: text = typeText(item); break;
    case Modified: text = modifiedText(item); break;
    }
    g_object_set(cell, "text", text.c_str(), nullptr);
}

Listing::Listing() {
    model = gtk_list_store_new(1, G_TYPE_POINTER);
    g_object_set_data(G_OBJECT(model), "listing", this);
    view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
    auto* tree = GTK_TREE_VIEW(view);
    gtk_tree_view_set_fixed_height_mode(tree, TRUE);
    gtk_tree_view_set_enable_search(tree, FALSE);
    gtk_tree_selection_set_mode(gtk_tree_view_get_selection(tree), GTK_SELECTION_MULTIPLE);

    const char* titles[] = {"Name", "On disk", "Share", "Apparent size", "Type", "Modified"};
    const int widths[] = {158, 112, 116, 132, 92, 174};
    for (int i = Name; i <= Modified; ++i) {
        auto* column = gtk_tree_view_column_new();
        gtk_tree_view_column_set_title(column, titles[i]);
        gtk_tree_view_column_set_sizing(column, GTK_TREE_VIEW_COLUMN_FIXED);
        gtk_tree_view_column_set_fixed_width(column, widths[i]);
        gtk_tree_view_column_set_resizable(column, TRUE);
        gtk_tree_view_column_set_expand(column, i == Name);
        if (i == Name) {
            auto* icon = gtk_cell_renderer_pixbuf_new();
            g_object_set(icon, "xpad", 6u, "stock-size", GTK_ICON_SIZE_MENU, nullptr);
            gtk_tree_view_column_pack_start(column, icon, FALSE);
            gtk_tree_view_column_set_cell_data_func(column, icon, render, GINT_TO_POINTER(Icon), nullptr);
        }
        auto* cell = i == Share ? gtk_cell_renderer_progress_new() : gtk_cell_renderer_text_new();
        bool number = i == Disk || i == Apparent;
        if (i != Share) g_object_set(cell, "ellipsize", PANGO_ELLIPSIZE_MIDDLE,
                                    "xalign", number ? 1.0 : 0.0, nullptr);
        gtk_cell_renderer_set_padding(cell, 8, i == Share ? 7 : 5);
        gtk_tree_view_column_pack_start(column, cell, TRUE);
        gtk_tree_view_column_set_cell_data_func(column, cell, render, GINT_TO_POINTER(i), nullptr);
        gtk_tree_sortable_set_sort_func(GTK_TREE_SORTABLE(model), i, compare, GINT_TO_POINTER(i), nullptr);
        gtk_tree_view_column_set_sort_column_id(column, i);
        gtk_tree_view_append_column(tree, column);
        gtk_tree_view_column_set_alignment(column, number ? 1.0f : 0.0f);
    }
}

Listing::~Listing() {
    g_object_unref(model);
}

void Listing::clear() {
    auto* sortable = GTK_TREE_SORTABLE(model);
    int column;
    GtkSortType order;
    if (gtk_tree_sortable_get_sort_column_id(sortable, &column, &order)) {
        previousSort = column;
        previousOrder = order;
    }
    gtk_tree_sortable_set_sort_column_id(sortable, GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID,
                                         GTK_SORT_ASCENDING);
    gtk_list_store_clear(model);
    rows.clear();
    total = {};
}

void Listing::update(Item item) {
    auto inserted = rows.try_emplace(item.name);
    Row& row = inserted.first->second;
    if (!inserted.second) {
        total.allocated -= row.item.allocated;
        total.apparent -= row.item.apparent;
        total.errors -= row.item.errors;
        total.mounts -= row.item.mounts;
        total.folders -= row.item.kind == Kind::Directory;
        total.completed -= row.item.complete;
    }
    row.item = std::move(item);
    total.add(row.item);
    if (inserted.second) {
        row.label = display(row.item.name);
        char* key = g_utf8_collate_key_for_filename(row.label.c_str(), -1);
        row.sortKey = key;
        g_free(key);
        gtk_list_store_insert_with_values(model, &row.iter, -1, 0, &row, -1);
    } else {
        gtk_list_store_set(model, &row.iter, 0, &row, -1);
    }
}

void Listing::finish() {
    auto* sortable = GTK_TREE_SORTABLE(model);
    if (!gtk_tree_sortable_get_sort_column_id(sortable, nullptr, nullptr))
        gtk_tree_sortable_set_sort_column_id(sortable, previousSort, previousOrder);
}

const Item& Listing::at(GtkTreePath* path) const {
    GtkTreeIter iter;
    gboolean found = gtk_tree_model_get_iter(GTK_TREE_MODEL(model), &iter, path);
    g_assert(found);
    return get(GTK_TREE_MODEL(model), &iter).item;
}

std::vector<Item> Listing::selected() const {
    std::vector<Item> items;
    auto* selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view));
    gtk_tree_selection_selected_foreach(selection,
        [](GtkTreeModel* m, GtkTreePath*, GtkTreeIter* iter, gpointer output) {
            static_cast<std::vector<Item>*>(output)->push_back(get(m, iter).item);
        }, &items);
    return items;
}

} // namespace dsa
