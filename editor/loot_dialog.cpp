#include "window.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace editor {
namespace {
template <class Entries>
std::string Percentage(const Entries& entries, float weight) {
    double sum = 0;
    for (const auto& entry : entries) sum += entry.weight;
    if (sum <= 0) return "-";
    return TextFormat("%.1f%%", weight * 100.0 / sum);
}
}  // namespace

void Window::EditDrops() {
    const auto& loot = doc_->Data().loot;
    const auto it = loot.find(brush_->id);
    const auto* table = it == loot.end() ? defaults_.FindTableForSource(brush_->id) : &it->second;
    if (!table || items_.empty()) throw std::runtime_error("No loot table or drop items defined");
    draft_ = *table;
    if (draft_.draw_counts.empty()) draft_.draw_counts.push_back({1, 1});
    outcome_ = outcome_scroll_ = draw_scroll_ = item_scroll_ = 0;
    Request(Dialog::Loot);
}

void Window::LootDialog(int x, int y) {
    Preview(brush_, Box(x + 16, y + 6, 32, 38));
    Label(x + 60, y + 17, Name(brush_) + "   /   DROP TABLE", accent);
    Label(x + 346, y + 17, "Only this vase variant on this map", muted);
    Label(x + 20, y + 65, "Choose how many draws to make, then what can drop. Each draw picks one outcome by weight.");
    Label(x + 20, y + 89, "Weights are relative. Hold Shift for steps of 10.", muted);
    const auto count = [&](int px, int py, int& value, int lo, int hi) {
        if (Button(Box(px, py, 24, 26), 0, "-", "", false, value > lo)) --value;
        Center(Box(px + 24, py, 30, 26), std::to_string(value));
        if (Button(Box(px + 54, py, 24, 26), 0, "+", "", false, value < hi)) ++value;
    };
    const auto weight = [&](int px, int py, float& value) {
        // Show hundredths as whole weights. Existing relative probabilities are unchanged.
        int units = int(std::round(value * 100));
        const int step = Shift() ? 10 : 1;
        if (Button(Box(px, py, 24, 26), 0, "-", "", false, units > 0)) value = std::max(0, units - step) / 100.f;
        Center(Box(px + 24, py, 40, 26), std::to_string(units), gold);
        if (Button(Box(px + 64, py, 24, 26), 0, "+", "", false, units < 999)) value = std::min(999, units + step) / 100.f;
    };
    const auto scroll = [&](int px, int py, int w, int size, int shown, int& pos) {
        const int limit = std::max(0, size - shown);
        if (limit == 0) {
            pos = 0;
            return;
        }
        if (Over(Box(px, py, w, 394))) pos -= int(GetMouseWheelMove());
        if (Button(Box(px + w - 68, py, 28, 26), ICON_ARROW_UP, "", "", false, pos > 0)) --pos;
        if (Button(Box(px + w - 36, py, 28, 26), ICON_ARROW_DOWN, "", "", false, pos < limit)) ++pos;
        pos = std::clamp(pos, 0, limit);
    };
    const int l = x + 20, m = x + 316, r = x + 648;
    const int start = y + 127;
    DrawLine(m - 12, start, m - 12, y + 512, border);
    DrawLine(r - 12, start, r - 12, y + 512, border);
    Label(l, start + 5, "1   DRAWS PER VASE", accent);
    Label(m, start + 5, "2   OUTCOMES", accent);
    Label(r, start + 5, "3   ITEMS IN OUTCOME", accent);
    auto& draws = draft_.draw_counts;
    scroll(l, start, 280, int(draws.size()), 7, draw_scroll_);
    Label(l, start + 43, "Count", muted);
    Label(l + 92, start + 43, "Weight", muted);
    Label(l + 190, start + 43, "Chance", muted);
    for (int row = 0; row < 7 && row + draw_scroll_ < int(draws.size()); ++row) {
        const int i = row + draw_scroll_, py = start + 70 + row * 39;
        auto& entry = draws[i];
        count(l, py, entry.count, 0, 16);
        weight(l + 86, py, entry.weight);
        Center(Box(l + 178, py, 68, 26), Percentage(draws, entry.weight));
        if (Button(Box(l + 248, py, 26, 26), ICON_CROSS_SMALL, "", "", false, draws.size() > 1)) {
            draws.erase(draws.begin() + i);
            break;
        }
    }
    if (Button(Box(l, y + 478, 272, 32), ICON_CIRCLE_ADD, "Add draw count", "", false, draws.size() < 17)) {
        draws.push_back({std::min(16, int(draws.size())), 0.1f});
        draw_scroll_ = std::max(0, int(draws.size()) - 7);
    }

    auto& outcomes = draft_.outcomes;
    scroll(m, start, 312, int(outcomes.size()), 7, outcome_scroll_);
    Label(m, start + 43, "Select", muted);
    Label(m + 130, start + 43, "Weight", muted);
    Label(m + 222, start + 43, "Chance", muted);
    for (int row = 0; row < 7 && row + outcome_scroll_ < int(outcomes.size()); ++row) {
        const int i = row + outcome_scroll_, py = start + 70 + row * 39;
        auto& choice = outcomes[i];
        const auto rect = Box(m, py - 4, 112, 34);
        Frame(rect, i == outcome_ ? selected : Over(rect) ? hover : raised, i == outcome_ ? accent : border);
        Label(m + 7, py + 5, std::to_string(i + 1), muted);
        for (int j = 0; j < std::min(3, int(choice.items.size())); ++j) {
            Preview(objects_.FindById(choice.items[j].object_id), Box(m + 26 + j * 24, py + 1, 24, 24));
        }
        if (choice.items.size() > 3) Label(m + 98, py + 4, "+");
        if (Hit(rect)) {
            outcome_ = i;
            item_scroll_ = 0;
        }
        weight(m + 122, py, choice.weight);
        Center(Box(m + 212, py, 68, 26), Percentage(outcomes, choice.weight));
        if (Button(Box(m + 282, py, 26, 26), ICON_CROSS_SMALL)) {
            outcomes.erase(outcomes.begin() + i);
            outcome_ = std::clamp(outcome_ - int(i < outcome_), 0, std::max(0, int(outcomes.size()) - 1));
            item_scroll_ = 0;
            break;
        }
    }
    if (Button(Box(m, y + 478, 308, 32), ICON_CIRCLE_ADD, "Add outcome")) {
        outcomes.push_back({.1f, {{items_.front()->id, 1, 1}}});
        outcome_ = int(outcomes.size()) - 1;
        outcome_scroll_ = std::max(0, int(outcomes.size()) - 7);
        item_scroll_ = 0;
    }
    if (!outcomes.empty()) {
        auto& entries = outcomes[outcome_].items;
        scroll(r, start, 328, int(entries.size()), 4, item_scroll_);
        Label(r, start + 43, "Outcome " + std::to_string(outcome_ + 1), muted);
        Label(r + 153, start + 43, "Min", muted);
        Label(r + 238, start + 43, "Max", muted);
        for (int row = 0; row < 4 && row + item_scroll_ < int(entries.size()); ++row) {
            const int i = row + item_scroll_, py = start + 70 + row * 68;
            auto& item = entries[i];
            auto current = objects_.FindById(item.object_id);
            const int idx = int(std::find(items_.begin(), items_.end(), current) - items_.begin());
            const int n = int(items_.size());
            if (Button(Box(r, py, 26, 26), ICON_ARROW_LEFT)) item.object_id = items_[(idx + n - 1) % n]->id;
            Preview(current, Box(r + 38, py - 4, 42, 34));
            if (Button(Box(r + 90, py, 26, 26), ICON_ARROW_RIGHT)) item.object_id = items_[(idx + 1) % n]->id;
            Label(r, py + 35, Name(current), ink, 310);
            count(r + 128, py, item.min_count, 1, 16);
            item.max_count = std::max(item.min_count, item.max_count);
            count(r + 212, py, item.max_count, item.min_count, 16);
            if (Button(Box(r + 300, py, 26, 26), ICON_CROSS_SMALL, "", "", false, entries.size() > 1)) {
                entries.erase(entries.begin() + i);
                break;
            }
        }
        if (Button(Box(r, y + 478, 326, 32), ICON_CIRCLE_ADD, "Add item to outcome", "", false, entries.size() < 16)) {
            entries.push_back({items_.front()->id, 1, 1});
            item_scroll_ = std::max(0, int(entries.size()) - 4);
        }
    } else Label(r, start + 45, "Add an outcome to choose items.", muted);

    DrawLine(l, y + 522, x + 976, y + 522, border);
    if (Button(Box(l, y + 560, 184, 36), ICON_RESTART, "Restore defaults")) {
        doc_->SetLoot(brush_->id, nullptr);
        Request(Dialog::None);
        Message(Name(brush_) + " now uses shared defaults");
    }
    if (Button(Box(l + 194, y + 560, 138, 36), ICON_BIN, "No drops")) {
        draws = {{0, 1.f}};
        draw_scroll_ = 0;
        error_.clear();
    }
    if (Button(Box(x + 718, y + 560, 110, 36), 0, "Cancel")) Request(Dialog::None);
    if (Button(Box(x + 840, y + 560, 136, 36), ICON_OK_TICK, "Apply", "", true)) {
        doc_->SetLoot(brush_->id, &draft_);
        Request(Dialog::None);
        Message("Applied to " + Name(brush_) + " on this map. Save the map to keep it.");
    }
}
}  // namespace editor
