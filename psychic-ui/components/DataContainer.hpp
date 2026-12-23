#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>
#include "psychic-ui/Div.hpp"
#include "psychic-ui/Window.hpp"

namespace psychic_ui {

    template<class T>
    class DataContainer : public Div {
    public:
        using ContainerData = std::vector<T>;
        using DivCallback = std::function<std::shared_ptr<Div>(const T &)>;

        explicit DataContainer(ContainerData data, DivCallback getDiv);

        const ContainerData &data() const;

        /**
         * Replace the data: the children are rebuilt by the next style pass, so before the next frame's layout (or
         * when it is added to a window)
         */
        template<class Self>
        Self &data(this Self &self, const ContainerData &data) {
            static_cast<DataContainer &>(self).updateData(data);
            return self;
        }



    protected:
        virtual void updateData(const ContainerData &data);
        void styleUpdated() override;
        ContainerData _data{};
        DivCallback   _getDiv{nullptr};
        bool          _dataChanged{true};

        // Make some of div's stuff protected since we manage our content
        using Div::add;
        using Div::remove;
        using Div::removeAll;

    private:
        void buildChildren();
    };

    template<class T>
    DataContainer<T>::DataContainer(typename DataContainer<T>::ContainerData data, DivCallback getDiv) :
        Div(),
        _data(std::move(data)),
        _getDiv(std::move(getDiv)) {
        tag("DataContainer");
    }

    template<class T>
    const typename DataContainer<T>::ContainerData &DataContainer<T>::data() const {
        return _data;
    }

    template<class T>
    void DataContainer<T>::updateData(const typename DataContainer<T>::ContainerData &data) {
        if (data != _data) {
            _data = data;
            _dataChanged = true;
            invalidateStyle(); // The style pass builds the children; an idle window needs a frame for it
        }
    }

    // Built here rather than in the constructor, which a subclass whose factory is called hasn't followed yet, nor when
    // the data is set, maybe by the click of a child it replaces
    template<class T>
    void DataContainer<T>::styleUpdated() {
        Div::styleUpdated();
        if (_dataChanged) {
            buildChildren();
        }
    }

    template<class T>
    void DataContainer<T>::buildChildren() {
        Window     *win     = window();
        const bool visible  = win && win->focusVisible();
        const auto focused  = std::ranges::find_if(_children, [](const auto &child) { return child->hasFocus(); });
        const bool hadFocus = focused != _children.end();
        const auto place    = static_cast<std::size_t>(std::distance(_children.begin(), focused));

        removeAll(); // The focus of a child comes to us
        _dataChanged = false;
        for (const auto &item: _data) {
            auto div = _getDiv(item);
            if (div) {
                add(div);
            }
            if (_dataChanged) {
                return; // Replaced by the callback: the next style pass starts over
            }
        }

        // The child that takes the place of the focused one takes its focus, unless it went elsewhere meanwhile
        if (win && hadFocus && place < _children.size() && win->focusedDiv() == this) {
            win->requestFocus(_children[place].get(), visible);
        }
    }


}

