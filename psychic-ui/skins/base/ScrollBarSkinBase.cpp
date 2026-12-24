#include "include/core/SkRect.h"
#include "ScrollBarSkinBase.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/components/ScrollBar.hpp"
#include "psychic-ui/style/Length.hpp"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {

    ScrollBarSkinBase::ScrollBarSkinBase() :
        ScrollBarSkin() {
        tag("ScrollBarSkinBase");
        _track = &add<Div>();
        _track->addClassName("track")
              .position(Position::Absolute)
              .width(Full)
              .height(Full);

        _thumb = &add<Div>();
        _thumb->addClassName("thumb")
              .position(Position::Absolute);
    }

    SkRect ScrollBarSkinBase::trackRect() const {
        return SkRect::Make(SkIRect::MakeXYWH(_track->x(), _track->y(), _track->getWidth(), _track->getHeight()));
    }

    SkRect ScrollBarSkinBase::thumbRect() const {
        return SkRect::Make(SkIRect::MakeXYWH(_thumb->x(), _thumb->y(), _thumb->getWidth(), _thumb->getHeight()));
    }

    void ScrollBarSkinBase::added() {
        ScrollBarSkin::added();
        setupDirection();
    }

    void ScrollBarSkinBase::styleUpdated() {
        ScrollBarSkin::styleUpdated();
        if (component() && component()->scrollDirection() != _direction) {
            _direction = component()->scrollDirection();
            setupDirection();
        }
    }

    void ScrollBarSkinBase::layoutUpdated() {
        ScrollBarSkin::layoutUpdated();
        placeThumb(); // The track and the thumb have their sizes now, for the first time in a new skin
    }

    void ScrollBarSkinBase::setupDirection() {
        if (_direction == ScrollDirection::Vertical) {
            _thumb->left(0.f)
                .right(0.f)
                .top(0)
                .bottom(Auto);
        } else {
            _thumb->left(0)
                .right(Auto)
                .top(0.f)
                .bottom(0.f);
        }
    }

    void ScrollBarSkinBase::updateScrollBar(bool enabled, float scrollPosition, float contentRatio) {
        this->enabled(enabled);
        const ScrollBar *bar = component();
        if (!bar) {
            return;
        }
        if (bar->scrollDirection() == ScrollDirection::Vertical) {
            _thumb->height(Length::percent(contentRatio * 100.0f));
        } else {
            _thumb->width(Length::percent(contentRatio * 100.0f));
        }
        _scrollPosition = scrollPosition;
        placeThumb();
    }

    void ScrollBarSkinBase::placeThumb() {
        const ScrollBar *bar = component();
        if (!bar) {
            return;
        }
        if (bar->scrollDirection() == ScrollDirection::Vertical) {
            _thumb->top((int) (_scrollPosition * (float) (_track->getHeight() - _thumb->getHeight())));
        } else {
            _thumb->left((int) (_scrollPosition * (float) (_track->getWidth() - _thumb->getWidth())));
        }
    }
}
