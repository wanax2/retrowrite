#pragma once
#include <QTextFormat>
#include <QString>

// Custom properties stored on Qt text formats.
namespace Prop {
enum : int {
    StyleName   = QTextFormat::UserProperty + 1,  // block: paragraph style name
    RevType     = QTextFormat::UserProperty + 2,  // char: RevKind
    RevAuthor   = QTextFormat::UserProperty + 3,  // char: author name
    RevTime     = QTextFormat::UserProperty + 4,  // char: seconds since epoch
    RevOrigFg   = QTextFormat::UserProperty + 5,  // char: original foreground (deletions)
    MergeField  = QTextFormat::UserProperty + 6,  // char: merge field name
    FieldCode   = QTextFormat::UserProperty + 7,  // char: power field code, e.g. DATE "MMMM d, yyyy"
    FieldId     = QTextFormat::UserProperty + 8,  // char: tells neighbouring fields apart
    DrawData    = QTextFormat::UserProperty + 9,  // image: the drawing's shapes (JSON), so it can be edited again
};
}

enum RevKind { RevNone = 0, RevInsert = 1, RevDelete = 2 };

// Layout units: 96 per inch (Qt logical pixels).
constexpr double kDpi = 96.0;
inline double inToPx(double in) { return in * kDpi; }
inline double ptToPx(double pt) { return pt * kDpi / 72.0; }
inline double pxToIn(double px) { return px / kDpi; }
inline double pxToPt(double px) { return px * 72.0 / kDpi; }

struct PageSetup {
    QString paper = "Letter";      // Letter, Legal, A4, A5
    bool landscape = false;
    double mt = 1, mb = 1, ml = 1, mr = 1;  // inches
    QString header;                // '#' = page number
    QString footer;
    bool firstPageHeader = true;   // show header/footer on page 1

    double widthIn() const;
    double heightIn() const;
    double widthPx() const { return inToPx(widthIn()); }
    double heightPx() const { return inToPx(heightIn()); }
};

inline double PageSetup::widthIn() const {
    double w = 8.5, h = 11;
    if (paper == "Legal") { w = 8.5; h = 14; }
    else if (paper == "A4") { w = 8.27; h = 11.69; }
    else if (paper == "A5") { w = 5.83; h = 8.27; }
    return landscape ? h : w;
}
inline double PageSetup::heightIn() const {
    double w = 8.5, h = 11;
    if (paper == "Legal") { w = 8.5; h = 14; }
    else if (paper == "A4") { w = 8.27; h = 11.69; }
    else if (paper == "A5") { w = 5.83; h = 8.27; }
    return landscape ? w : h;
}
