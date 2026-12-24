#pragma once

#include <iostream>
#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include "Button.hpp"
#include "DataContainer.hpp"

namespace psychic_ui {

    template<class T = std::string>
    class Tabs : public DataContainer<T> {
    public:
        using TabData = typename DataContainer<T>::ContainerData;
        using LabelCallback = std::function<std::string(const T &)>;
        using TabChanged = std::function<void(const T &)>;

        Tabs(const TabData &data, LabelCallback getLabel, TabChanged tabChanged = nullptr);

        template<class Self>
        Self &select(this Self &self, const T &item) {
            static_cast<Tabs &>(self).updateSelected(item);
            return self;
        }

        std::string label(const T &data) const;



    protected:
        void updateData(const typename DataContainer<T>::ContainerData &data) override;
        void updateSelected(const T &item);
        std::shared_ptr<Button> getTab(const T &item);
        void updateSelection();
        LabelCallback         _getLabel{nullptr};
        const T               *_selected{nullptr};
        std::vector<Button *> _buttons{};
        TabChanged            _tabChanged{nullptr};
    };

    template<class T>
    Tabs<T>::Tabs(const TabData &data, LabelCallback getLabel, TabChanged tabChanged) :
        DataContainer<T>(data, [this](const T &item) { return getTab(item); }),
        _getLabel(std::move(getLabel)),
        _tabChanged(std::move(tabChanged)) {
        this->tag("Tabs");
        this->_defaultStyle.shrink(0);
    }

    template<class T>
    std::shared_ptr<Button> Tabs<T>::getTab(const T &item) {
        auto tab = std::make_shared<Button>(
            label(item),
            [&]() {
                if (!_selected || item != *_selected) {
                    updateSelected(item);
                    if (_tabChanged) {
                        _tabChanged(item);
                    }
                }
            }
        );
        tab->toggle(true)
           .autoToggle(false);
        _buttons.push_back(tab.get());

        // TODO: This is here for now, until we have a clearer DataContainer lifecycle
        updateSelection();

        return tab;
    }

    template<class T>
    std::string Tabs<T>::label(const T &data) const {
        return _getLabel(data);
    }

    template<class T>
    void Tabs<T>::updateSelected(const T &item) {
        // Find item in data since (pardon my C++ knowledge at this time) when initializing with a temporary data source
        // and selecting from this data source, the pointer becomes invalid once the original data source expired.
        auto res = std::find(this->_data.cbegin(), this->_data.cend(), item);
        if (res != this->_data.cend()) {
            _selected = &(*res);
        } else {
            _selected = nullptr;
        }
        updateSelection();
    }

    template<class T>
    void Tabs<T>::updateSelection() {
        // Past the last one when none is selected
        const auto end = this->_data.cend();
        auto       pos = std::distance(this->_data.cbegin(), _selected ? std::find(this->_data.cbegin(), end, *_selected) : end);
        for (unsigned int i   = 0; i < _buttons.size(); ++i) {
            _buttons[i]->selected(i == pos);
        }
    }

    template<class T>
    void Tabs<T>::updateData(const typename DataContainer<T>::ContainerData &data) {
        if (data == this->_data) {
            return; // The container keeps the tabs it has, or is about to build: they are still ours to select
        }
        _selected = nullptr;
        _buttons.clear();
        DataContainer<T>::updateData(data);
    }

}
