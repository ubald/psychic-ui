#include <memory>
#include <utility>
#include <vector>
#include "DataContainer.hpp"
#include "Menu.hpp"
#include "MenuBar.hpp"
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Popup.hpp>

namespace psychic_ui {

    namespace {
        // Some items make no child, so a trigger's position in the bar isn't its index in the data.
        struct MenuTrigger final : Button {
            explicit MenuTrigger(std::shared_ptr<SubMenuItem> sub) :
                Button(sub->label),
                item(std::move(sub)) {
                toggle(true);
            }

            const std::shared_ptr<SubMenuItem> item;
        };
    }

    MenuBar::MenuBar(const std::vector<std::shared_ptr<MenuItem>> &items) :
        DataContainer<std::shared_ptr<MenuItem>>(
            items,
            [this](const std::shared_ptr<MenuItem> &item) { return getItemDiv(item); }
        ) {
        tag("MenuBar");

        _defaultStyle.shrink(0);
    }

    std::shared_ptr<Div> MenuBar::getItemDiv(const std::shared_ptr<MenuItem> &item) {
        auto simple = std::dynamic_pointer_cast<SimpleMenuItem>(item);
        if (simple) {
            return std::make_shared<Button>(simple->label, simple->callback);
        }

        auto sub = std::dynamic_pointer_cast<SubMenuItem>(item);
        if (sub) {
            auto menuItem = std::make_shared<MenuTrigger>(std::move(sub));
            // The button owns these slots: a raw pointer to it, as a shared_ptr would keep it alive forever
            menuItem->onClick(
                [this, button = menuItem.get()]() {
                    if (button->item.get() == currentMenuItem) {
                        window()->closeMenu();
                    } else {
                        openMenu(button, button->item.get());
                    }
                }
            );
            menuItem->onMouseEnter(
                [this, button = menuItem.get()]() {
                    if (_menuOpen) {
                        openMenu(button, button->item.get());
                    }
                }
            );
            // The bar selects the trigger once its menu has opened successfully.
            menuItem->autoToggle(false);
            return menuItem;
        }

        return nullptr;
    }

    void MenuBar::openMenu(Button *menuItemButton, SubMenuItem *sub) {
        if (sub == currentMenuItem) {
            return;
        }

        // Under its trigger; the bar still takes the mouse, so that hovering another trigger switches menus
        const auto keepAlive = shared_from_this(); // A menuOpened handler can remove the bar
        Window    *w = window();
        Menu      &menu = w->openMenu(sub->items, *menuItemButton, Side::Bottom, PopupAlign::Start);
        if (!menu.isOpen()) {
            // Closed by a handler as it opened, before we count it as open. The bar may have opened another since.
            if (currentMenuItem != sub) {
                menuItemButton->selected(false);
            }
            return;
        }
        if (window() != w) {
            menuItemButton->selected(false);
            menu.close();
            return;
        }
        menu.passThrough(*this);
        menu.navigatedOut = [this](const int step) { openNeighbor(step); };
        _menu           = std::static_pointer_cast<Menu>(menu.shared_from_this());
        currentMenuItem = sub;
        _menuOpen       = true;

        for (auto &child: _children) {
            auto menuButton = std::dynamic_pointer_cast<Button>(child);
            if (menuButton) {
                menuButton->selected(menuButton.get() == menuItemButton);
            }
        }
    }

    void MenuBar::openNeighbor(const int step) {
        // The triggers that open menus, in order
        std::vector<MenuTrigger *> triggers{};
        for (const auto &child: _children) {
            if (auto *trigger = dynamic_cast<MenuTrigger *>(child.get())) {
                triggers.push_back(trigger);
            }
        }
        const auto count = static_cast<int>(triggers.size());
        for (int i = 0; i < count; ++i) {
            if (triggers[i]->item.get() == currentMenuItem) {
                auto *button = triggers[(i + step + count) % count];
                openMenu(button, button->item.get());
                return;
            }
        }
    }

    void MenuBar::resetMenu() {
        if (!_menuOpen) {
            return;
        }
        if (auto menu = _menu.lock()) {
            menu->navigatedOut = nullptr;
        }
        _menu.reset();
        _menuOpen       = false;
        currentMenuItem = nullptr;
        for (auto &child: _children) {
            if (auto button = std::dynamic_pointer_cast<Button>(child)) {
                button->selected(false);
            }
        }
    }

    void MenuBar::addedToRender() {
        DataContainer<std::shared_ptr<MenuItem>>::addedToRender();
        _menuClosedSlot = window()->menuClosed.subscribe([this]() {
            if (auto menu = _menu.lock(); !menu || !menu->isOpen()) {
                resetMenu();
            }
        });
    }

    void MenuBar::removedFromRender() {
        DataContainer<std::shared_ptr<MenuItem>>::removedFromRender();
        _menuClosedSlot.disconnect();
        // The overlay checks anchors at layout. The bar may be back (or gone for good) by then.
        const auto menu = _menu.lock();
        resetMenu();
        if (menu) {
            menu->close();
        }
    }

}
