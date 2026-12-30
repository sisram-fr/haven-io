// haven-io: which information page the screen shows (see page_picker.h).
#include "display/page_picker.h"

int PagePicker::position(int nowSeconds) const {
    if (held_) return index_;
    return index_ + (nowSeconds - anchorSeconds_) / secondsPerPage_;
}

int PagePicker::current(int nowSeconds, int pageCount) const {
    if (pageCount < 1) return 0;
    const int page = position(nowSeconds) % pageCount;
    return page < 0 ? page + pageCount : page;  // "previous" from the first page: the last one
}

void PagePicker::previous(int nowSeconds) {
    index_ = position(nowSeconds) - 1;
    anchorSeconds_ = nowSeconds;  // looping: the chosen page stays a full period
}

void PagePicker::next(int nowSeconds) {
    index_ = position(nowSeconds) + 1;
    anchorSeconds_ = nowSeconds;
}

void PagePicker::hold(int nowSeconds) {
    index_ = position(nowSeconds);
    anchorSeconds_ = nowSeconds;
    held_ = true;
}

void PagePicker::loop(int nowSeconds) {
    index_ = position(nowSeconds);
    anchorSeconds_ = nowSeconds;
    held_ = false;
}
