// haven-io: which information page the screen shows: the pages loop (one every few seconds),
// and the web interface can go to the previous or next page, hold the screen on a page, and
// start the loop again. Without any hardware: tested on the PC (pio test -e native).
// The pages are built again at each display (their number can change): the index wraps around.
#ifndef PAGE_PICKER_H
#define PAGE_PICKER_H

class PagePicker {
public:
    explicit PagePicker(int secondsPerPage) : secondsPerPage_(secondsPerPage) {}

    // nowSeconds: seconds since start; pageCount: pages shown now (at least 1).
    int current(int nowSeconds, int pageCount) const;
    bool held() const { return held_; }

    // Previous / next page: held, it stays there; looping, the loop goes on from it.
    void previous(int nowSeconds);
    void next(int nowSeconds);
    void hold(int nowSeconds);  // stops on the page shown now
    void loop(int nowSeconds);  // the pages loop again, from the page shown now

private:
    int position(int nowSeconds) const;  // page number before wrapping around

    int secondsPerPage_;
    bool held_ = false;
    int index_ = 0;        // page at anchorSeconds_
    int anchorSeconds_ = 0;
};

#endif // PAGE_PICKER_H
