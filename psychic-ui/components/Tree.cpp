#include <algorithm>
#include <iterator>
#include <memory>
#include <string_view>
#include <vector>
#include "Tree.hpp"
#include "Icon.hpp"
#include "Label.hpp"
#include "psychic-ui/Window.hpp"
#include "psychic-ui/Div.hpp"
#include "Rows.hpp"
#include "psychic-ui/psychic-ui.hpp"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {

    // region Row

    TreeRow::TreeRow(TreeNode &node) :
        SelectableRow(),
        _node(&node) {
        tag("TreeRow");

        _indent = &add<Div>();
        _indent->addClassName("indent")
               .shrink(0);
        _disclosure = &add<Icon>();
        _disclosure->addClassName("disclosure")
                   .shrink(0);
        _disclosure->onClick(
            [this]() {
                if (_node->hasChildren()) {
                    _node->toggle();
                }
            }
        );
        _disclosure->onDoubleClick([]() {}); // Two clicks on it are two toggles, not three
        _icon = &add<Icon>();
        _icon->addClassName("icon")
             .display(Display::None);
        auto &text = add<Div>();
        text.addClassName("text")
            .grow(1)
            .shrink(1);
        _label = &text.add<Label>();
        _label->addClassName("label");
        _secondary = &text.add<Label>();
        _secondary->addClassName("secondary")
                  .display(Display::None);
        _trailing = &add<Label>();
        _trailing->addClassName("trailing")
                 .display(Display::None);

        doubleClicked.subscribe(
            [this]() {
                if (_node->hasChildren()) {
                    _node->toggle();
                }
            }
        );
    }

    Div &TreeRow::leading() {
        if (!_leading) {
            // After the icon, before the text
            const auto index = static_cast<unsigned int>(std::distance(
                _children.begin(), std::ranges::find_if(_children, [this](const auto &child) {
                    return child.get() == _icon;
                }))) + 1;
            _leading = &add(index, std::make_shared<Div>());
            _leading->addClassName("leading")
                    .shrink(0);
        }
        return *_leading;
    }

    // endregion

    // region Node

    TreeNode::TreeNode(const std::string &label, const std::string &icon) :
        Div() {
        tag("TreeNode");
        _defaultStyle.direction(Direction::Column)
            .shrink(0);
        _row = &add<TreeRow>(*this);
        _children = &add<Div>();
        _children->addClassName("children")
                 .direction(Direction::Column)
                 .display(Display::None);
        updateLabel(label);
        updateIcon(icon);
        updateDisclosure();
    }

    TreeNode &TreeNode::node(const std::string &label, const std::string &icon) {
        auto &child = _children->add<TreeNode>(label, icon);
        updateDisclosure();
        return child;
    }

    std::vector<TreeNode *> TreeNode::nodes() const {
        std::vector<TreeNode *> nodes{};
        for (const auto &child: _children->children()) {
            if (auto node = std::dynamic_pointer_cast<TreeNode>(child)) {
                nodes.push_back(node.get());
            }
        }
        return nodes;
    }

    bool TreeNode::hasChildren() const {
        return !_children->children().empty();
    }

    TreeNode *TreeNode::parentNode() {
        // In its parent node's `.children`
        Div *container = parent();
        return container ? dynamic_cast<TreeNode *>(container->parent()) : nullptr;
    }

    Tree *TreeNode::tree() {
        for (Div *div = parent(); div; div = div->parent()) {
            if (auto *t = dynamic_cast<Tree *>(div)) {
                return t;
            }
        }
        return nullptr;
    }

    std::string TreeNode::label() const {
        return _row->_label->text();
    }

    void TreeNode::updateLabel(const std::string &label) {
        _row->_label->text(label);
    }

    void TreeNode::updateIcon(const std::string_view icon) {
        _row->_icon->name(icon)
                   .display(icon.empty() ? Display::None : Display::Flex);
    }

    void TreeNode::updateSecondary(const std::string &secondary) {
        _row->_secondary->text(secondary)
                        .display(secondary.empty() ? Display::None : Display::Flex);
    }

    void TreeNode::updateTrailing(const std::string &trailing) {
        _row->_trailing->text(trailing)
                       .display(trailing.empty() ? Display::None : Display::Flex);
    }

    void TreeNode::updateExpanded(const bool expanded) {
        if (expanded == _expanded) {
            return;
        }
        _expanded = expanded;
        _children->display(_expanded ? Display::Flex : Display::None);
        if (_expanded) {
            addClassName("expanded");
            _children->addClassName("open");
        } else {
            removeClassName("expanded");
            _children->removeClassName("open");
        }
        updateDisclosure();
        if (Tree *t = tree()) {
            if (!_expanded) {
                const auto weakRow  = _row->weak_from_this();
                const auto weakTree = t->weak_from_this();
                t->collapsed(*this); // May select or focus us
                if (!Tree::stillIn(weakTree, weakRow)) {
                    return;
                }
            }
            t->expansionChanged.emit(this, _expanded);
        }
    }

    void TreeNode::updateDisclosure() {
        std::string icon{};
        if (hasChildren()) {
            icon = _expanded ? "chevron-down" : "disclosure";
        }
        _row->_disclosure->name(icon);
    }

    void TreeNode::added() {
        Div::added();
        if (TreeNode *parentNode = this->parentNode()) {
            _level = parentNode->_level + 1;
            parentNode->updateDisclosure(); // Added to its children by hand
        } else {
            _level = 0;
        }
        Tree *t = tree();
        updateLevel(t ? t->indent() : 16.0f);
        if (t) {
            t->adopt(*this);
        }
    }

    void TreeNode::joined() {
        Div::joined();
        if (Tree *t = tree()) {
            t->selectAdopted(*this);
        }
    }

    void TreeNode::updateLevel(const float indent) {
        if (const TreeNode *parentNode = this->parentNode()) {
            _level = parentNode->_level + 1;
        }
        _row->_indent->width(static_cast<float>(_level) * indent);
        for (TreeNode *child: nodes()) {
            child->updateLevel(indent);
        }
    }

    // endregion

    // region Tree

    Tree::Tree() :
        RowGroup() {
        tag("Tree");
        _defaultStyle.direction(Direction::Column);
    }

    TreeNode &Tree::node(const std::string &label, const std::string &icon) {
        return add<TreeNode>(label, icon);
    }

    std::vector<TreeNode *> Tree::nodes() const {
        std::vector<TreeNode *> nodes{};
        for (const auto &child: _children) {
            if (auto node = std::dynamic_pointer_cast<TreeNode>(child)) {
                nodes.push_back(node.get());
            }
        }
        return nodes;
    }

    namespace {
        void visibleRows(const std::vector<TreeNode *> &nodes, std::vector<SelectableRow *> &rows) {
            for (const TreeNode *node: nodes) {
                rows.push_back(&node->row());
                if (node->expanded()) {
                    visibleRows(node->nodes(), rows);
                }
            }
        }

        void allNodes(TreeNode &node, std::vector<TreeNode *> &nodes) {
            nodes.push_back(&node);
            for (TreeNode *child: node.nodes()) {
                allNodes(*child, nodes);
            }
        }
    }

    std::vector<SelectableRow *> Tree::rows() const {
        std::vector<SelectableRow *> rows{};
        visibleRows(nodes(), rows);
        return rows;
    }

    TreeNode *Tree::selectedNode() const {
        auto *row = dynamic_cast<TreeRow *>(_selection);
        return row ? &row->node() : nullptr;
    }

    void Tree::selectionUpdated() {
        selectionChanged.emit(selectedNode());
    }

    void Tree::updateIndent(const float indent) {
        _indent = indent;
        for (TreeNode *node: nodes()) {
            node->updateLevel(_indent);
        }
    }

    void Tree::adopt(TreeNode &node) {
        std::vector<TreeNode *> subtree{};
        allNodes(node, subtree);
        for (const TreeNode *n: subtree) {
            rowAdded(n->_row);
        }
        if (!_tabStop || !_selection) {
            updateTabStop(); // The first visible row, which may have changed
        }
    }

    void Tree::selectAdopted(TreeNode &node) {
        std::vector<TreeNode *> subtree{};
        allNodes(node, subtree);
        std::vector<SelectableRow *> joined{};
        for (const TreeNode *n: subtree) {
            joined.push_back(n->_row);
        }
        selectJoined(joined);
    }

    void Tree::collapsed(TreeNode &node) {
        // Whether a row is hidden in the node: one of its descendants
        const auto inside = [&node](const Div *div) {
            for (const Div *ancestor = div ? div->parent() : nullptr; ancestor; ancestor = ancestor->parent()) {
                if (ancestor == node._children) {
                    return true;
                }
            }
            return false;
        };
        bool refocus = false;
        for (const SelectableRow *row: RowGroup::rows()) {
            refocus = refocus || (row->hasFocus() && inside(row));
        }
        const auto weakRow  = node._row->weak_from_this();
        const auto weakTree = weak_from_this();
        if (inside(_selection)) {
            updateSelection(node._row);
            if (!stillIn(weakTree, weakRow)) {
                return;
            }
        }
        if (Window *win = window(); win && refocus) {
            win->requestFocus(node._row, win->focusVisible());
            if (!stillIn(weakTree, weakRow)) {
                return; // Removed by a focus handler
            }
        }
        if (inside(_tabStop)) {
            updateTabStop(node._row);
        }
    }

    bool Tree::handleRowKey(SelectableRow *row, const Key key, const Mod mod) {
        auto     *treeRow = dynamic_cast<TreeRow *>(row);
        TreeNode *node    = treeRow && reaches(*treeRow) ? &treeRow->node() : nullptr;
        if (node) {
            switch (key) {
                case Key::RIGHT:
                    if (node->hasChildren()) {
                        if (!node->expanded()) {
                            node->expanded(true);
                        } else {
                            // The first child the keyboard reaches
                            const auto children = node->nodes();
                            const auto child    = std::ranges::find_if(children, [this](const TreeNode *n) { return reaches(n->row()); });
                            if (child != children.end()) {
                                moveTo(&(*child)->row());
                            }
                        }
                    }
                    return true;
                case Key::LEFT:
                    if (node->hasChildren() && node->expanded()) {
                        node->expanded(false);
                    } else if (const TreeNode *parent = node->parentNode(); parent && reaches(parent->row())) {
                        moveTo(&parent->row());
                    }
                    return true;
                case Key::ENTER:
                case Key::KP_ENTER:
                    if (node->hasChildren()) {
                        node->toggle();
                    }
                    return true;
                default:
                    break;
            }
        }
        return RowGroup::handleRowKey(row, key, mod);
    }

    // endregion
}
