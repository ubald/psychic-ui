#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>
#include "include/core/SkRect.h"
#include "Rows.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/Focus.hpp"
#include "psychic-ui/Window.hpp"
#include "psychic-ui/psychic-ui.hpp"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {

    // region Row

    SelectableRow::SelectableRow() :
        Div() {
        tag("SelectableRow");
        _defaultStyle.direction(Direction::Row)
            .alignItems(Align::Center)
            .shrink(0);

        clicked.subscribe(
            [this](const MouseEvent &click) {
                if (!_enabled) {
                    return;
                }
                if (selectsOnClick(click)) {
                    RowGroup  *rows     = group();
                    const auto weakRow  = weak_from_this();
                    const auto weakRows = rows ? rows->weak_from_this() : std::weak_ptr<Div>{};
                    updateSelected(true);
                    if (rows && !RowGroup::stillIn(weakRows, weakRow)) {
                        return;
                    }
                } else if (RowGroup *rows = group()) {
                    rows->updateTabStop(this); // Tab goes on from here, until the focus leaves the group
                }
                if (window()) {
                    window()->requestFocus(this); // The keyboard goes on from here; no ring for a click
                }
            }
        );
    }

    SelectableRow::~SelectableRow() {
        if (const auto rows = owner()) {
            _owner.reset();
            rows->forget(this);
        }
    }

    std::shared_ptr<RowGroup> SelectableRow::owner() const {
        return std::dynamic_pointer_cast<RowGroup>(_owner.lock());
    }

    void SelectableRow::removed() {
        if (const auto rows = owner()) {
            _owner.reset();
            rows->forget(this);
        }
        Div::removed();
    }

    RowGroup *SelectableRow::group() {
        for (Div *div = parent(); div; div = div->parent()) {
            if (auto *group = dynamic_cast<RowGroup *>(div)) {
                return group;
            }
        }
        return nullptr;
    }

    void SelectableRow::added() {
        Div::added();
        if (RowGroup *rows = group()) {
            rows->rowAdded(this);
        }
    }

    void SelectableRow::joined() {
        Div::joined();
        if (!_selected) {
            return;
        }
        if (RowGroup *rows = group()) {
            rows->selectJoined({this});
        }
    }

    void SelectableRow::updateSelected(const bool selected) {
        RowGroup *rows = group();
        if (!rows) {
            setSelected(selected); // Not in a group yet: only itself
            return;
        }
        if (selected) {
            rows->updateSelection(this);
        } else if (rows->selection() == this) {
            rows->updateSelection(nullptr);
        }
    }

    void SelectableRow::setSelected(const bool selected) {
        if (selected == _selected) {
            return;
        }
        _selected = selected;
        if (_selected) {
            addClassName(selectionClass());
        } else {
            removeClassName(selectionClass());
        }
    }

    // endregion

    // region Group

    RowGroup::RowGroup() :
        Div() {
        tag("RowGroup");

        keyPressed.subscribe(
            [this](const Key key, const Mod mod) {
                if (!_enabled || mod.shortcut()) {
                    return false;
                }
                // The row with the focus (the focus is in the group, maybe deeper), else the selection
                SelectableRow *row  = nullptr;
                SelectableRow *lost = nullptr;
                for (SelectableRow *candidate: rows()) {
                    if (candidate->hasFocus()) {
                        row = candidate;
                        break;
                    }
                    if (candidate == _tabStop && !reaches(*candidate)) {
                        lost = candidate;
                    }
                }
                // A row hidden while it had the focus lost it to the group: Up and Down go on from its place
                if (!row && (key == Key::UP || key == Key::DOWN)) {
                    row = lost;
                }
                return handleRowKey(row ? row : _selection, key, mod);
            }
        );

        // Where the keyboard only moves the focus, Tab comes back to the selection
        blurred.subscribe(
            [this]() {
                if (!selectionFollowsFocus()) {
                    updateTabStop();
                }
            }
        );
    }

    RowGroup::~RowGroup() = default;

    namespace {
        void collectRows(const Div &div, std::vector<SelectableRow *> &rows) {
            for (const auto &child: div.children()) {
                if (auto row = std::dynamic_pointer_cast<SelectableRow>(child)) {
                    rows.push_back(row.get());
                }
                collectRows(*child, rows);
            }
        }
    }

    std::vector<SelectableRow *> RowGroup::rows() const {
        std::vector<SelectableRow *> rows{};
        collectRows(*this, rows);
        return rows;
    }

    int RowGroup::selectedIndex() const {
        if (!_selection) {
            return -1;
        }
        const auto all = rows();
        const auto it  = std::ranges::find(all, _selection);
        return it == all.end() ? -1 : static_cast<int>(std::distance(all.begin(), it));
    }

    void RowGroup::updateSelection(SelectableRow *row) {
        if (row == _selection) {
            return;
        }
        if (_selection) {
            _selection->setSelected(false);
        }
        _selection = row;
        if (_selection) {
            _selection->setSelected(true);
            _selection->_owner = weak_from_this();
        }
        updateTabStop(_selection);
        selectionUpdated();
    }

    void RowGroup::updateSelection(const int index) {
        const auto all = rows();
        updateSelection(index >= 0 && std::cmp_less(index, all.size()) ? all[static_cast<std::size_t>(index)] : nullptr);
    }

    void RowGroup::rowAdded(SelectableRow *row) {
        row->_owner = weak_from_this(); // Until it leaves: it tells us then
        if (!_tabStop) {
            updateTabStop(row);
        } else if (row != _tabStop) {
            row->_focusEnabled = false;
        }
    }

    void RowGroup::selectJoined(const std::vector<SelectableRow *> &joined) {
        SelectableRow *row = nullptr;
        for (SelectableRow *candidate: joined) {
            if (candidate->_selected && candidate != _selection) {
                if (row) {
                    row->setSelected(false); // Only one stays: the handler hears of that one alone
                }
                row = candidate;
            }
        }
        if (!row) {
            return;
        }
        const auto weakRow  = row->weak_from_this();
        const auto weakRows = weak_from_this();
        row->_selected = false;
        updateSelection(row);
        stillIn(weakRows, weakRow); // Its handler may have removed the row, or us: forget the row then
    }

    void RowGroup::updateTabStop(SelectableRow *row) {
        if (!row) {
            row = restingTabStop();
            if (row && !reaches(*row)) {
                row = nullptr;
            }
        }
        if (!row) {
            const auto all = rows();
            const auto it  = std::ranges::find_if(all, [this](const SelectableRow *r) { return reaches(*r); });
            if (it != all.end()) {
                row = *it;
            } else if (!all.empty()) {
                row = all.front();
            }
        }
        if (row == _tabStop) {
            return;
        }
        if (_tabStop) {
            _tabStop->_focusEnabled = false;
        }
        _tabStop = row;
        if (_tabStop) {
            _tabStop->_focusEnabled = true;
            _tabStop->_owner = weak_from_this();
        }
    }

    void RowGroup::updateTabStops() {
        if (!hasFocus() || !_tabStop || !reaches(*_tabStop)) {
            updateTabStop();
        }
    }

    bool RowGroup::reaches(const SelectableRow &row) const {
        for (const Div *div = &row; div != this; div = div->parent()) {
            if (!div) {
                return false; // It left with what held it, which didn't tell us
            }
            if (!detail::allowsFocus(*div)) {
                return false;
            }
        }
        return true;
    }

    void RowGroup::forget(SelectableRow *row) {
        if (_reordering) {
            return;
        }
        if (row && row->_owner.lock().get() == this) {
            row->_owner.reset();
        }
        if (_tabStop == row) {
            _tabStop = nullptr; // Another one takes its place when Tab next looks for it (updateTabStops)
        }
        if (_selection == row) {
            _selection = nullptr;
            selectionUpdated();
        }
    }

    bool RowGroup::stillIn(const std::weak_ptr<Div> &group, const std::weak_ptr<Div> &row) {
        const auto rows = std::dynamic_pointer_cast<RowGroup>(group.lock());
        if (!rows) {
            return false;
        }
        // Looked for from the group down: the parents a row had may be gone. All of them, a tree hides some.
        auto       all  = rows->RowGroup::rows();
        const auto kept = std::dynamic_pointer_cast<SelectableRow>(row.lock());
        if (kept && std::ranges::find(all, kept.get()) != all.end()) {
            return true;
        }
        if (kept) {
            rows->forget(kept.get()); // A tree's row isn't told that its node left
            all = rows->RowGroup::rows(); // That calls the handler too
        }
        if (rows->_tabStop && std::ranges::find(all, rows->_tabStop) == all.end()) {
            rows->_tabStop = nullptr; // A nested row left with its parent, which stayed alive
        }
        if (!rows->_tabStop) {
            // The focused row, for Tab to go on from it
            const auto focused = std::ranges::find_if(all, [](const SelectableRow *r) { return r->hasFocus(); });
            rows->updateTabStop(focused != all.end() ? *focused : nullptr);
        }
        return false;
    }

    void RowGroup::reorder(Div &container, const std::vector<std::shared_ptr<Div>> &children) {
        Window *win     = window();
        Div    *focused = nullptr;
        for (const auto &child: children) {
            if (child->hasFocus()) {
                focused = child.get();
            }
        }
        const bool visible = win && win->focusVisible();
        _reordering = true;
        container.removeAll();
        for (const auto &child: children) {
            container.add(child);
        }
        _reordering = false;
        if (focused && win) {
            win->requestFocus(focused, visible);
        }
    }

    bool RowGroup::handleRowKey(SelectableRow *row, const Key key, const Mod /*mod*/) {
        auto all = rows();
        // Up and Down go from the row's place, even if it was hidden or disabled meanwhile
        const SelectableRow *from = key == Key::UP || key == Key::DOWN ? row : nullptr;
        std::erase_if(all, [this, from](const SelectableRow *other) { return other != from && !reaches(*other); });
        if (all.empty()) {
            return false;
        }
        const auto it = std::ranges::find(all, row);
        switch (key) {
            case Key::DOWN:
                if (it == all.end()) {
                    moveTo(all.front());
                } else if (std::next(it) != all.end()) {
                    moveTo(*std::next(it));
                }
                return true;
            case Key::UP:
                if (it == all.end()) {
                    moveTo(all.back());
                } else if (it != all.begin()) {
                    moveTo(*std::prev(it));
                }
                return true;
            case Key::HOME:
                moveTo(all.front());
                return true;
            case Key::SPACE:
                if (!row || !row->hasFocus()) {
                    return false; // The focus is elsewhere in the group (a disabled sort header), not on a row
                }
                if (it == all.end()) {
                    return false; // Disabled or hidden since it took the focus
                }
                moveTo(row);
                return true;
            case Key::END:
                moveTo(all.back());
                return true;
            default:
                return false;
        }
    }

    void RowGroup::moveTo(SelectableRow *row) {
        if (!row) {
            return;
        }
        const auto weakRow  = row->weak_from_this();
        const auto weakRows = weak_from_this();
        if (selectionFollowsFocus()) {
            updateSelection(row);
        } else {
            updateTabStop(row); // Focused rows take the focus ring: it has to be the Tab stop
        }
        if (!stillIn(weakRows, weakRow)) {
            return;
        }
        if (window()) {
            window()->requestFocus(row, true);
        }
        if (!stillIn(weakRows, weakRow)) {
            return; // Removed by a focus handler
        }
        // Its border box (rows don't scroll)
        row->scrollIntoView(SkRect::MakeWH(static_cast<float>(row->getWidth()), static_cast<float>(row->getHeight())));
    }

    // endregion
}
