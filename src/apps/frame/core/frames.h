// frames.h - the model of the Framework look (Ashton-Tate Framework, 1984-88): a desktop of
// FRAMES. Every frame has a label and a type:
//   word         text (paragraphs)
//   spreadsheet  a worksheet (the spreadsheet app's Sheet: formulas, @functions, .WK1)
//   database     named fields across, records down
//   graph        a bar / line / pie chart of a range of a spreadsheet frame
//   outline      a container: its frames are its numbered outline entries (1, 1.1, ...)
//   empty        a frame with only a label (and room for notes)
// Frames on the desktop have a position and size; frames inside an outline are shown through it.
// A desktop is saved as one text file (.FWX) - spreadsheets inside it as .WK1 data.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "sheet.h"

namespace fw {

enum FrameType { FT_EMPTY = 0, FT_WORD, FT_SHEET, FT_DB, FT_GRAPH, FT_OUTLINE, FT_COUNT };
const char* typeName(int t);        // "Word", "Spreadsheet" ...
enum GraphKind { GK_BAR = 0, GK_STACKED, GK_LINE, GK_PIE, GK_COUNT };
const char* graphName(int k);

struct Frame {
    int id = 0;
    std::string label;
    int type = FT_EMPTY;
    int parent = -1;                 // -1: on the desktop; else the outline frame holding it
    std::vector<int> kids;           // outline frames: their entries, in order
    int x = 2, y = 2, w = 40, h = 10;  // desktop position (inside the desktop area)
    std::string text;                // word frames (and the notes of empty / outline frames)
    std::unique_ptr<sheet::Sheet> sheet;  // spreadsheet frames
    std::vector<std::string> fields; // database frames
    std::vector<std::vector<std::string>> rows;
    int graphKind = GK_BAR, source = -1;  // graph frames: the spreadsheet frame and range
    std::string range;
    bool rowsAreSeries = false;      // graph: series along rows (else down columns)
    bool deleted = false;
    // view state (not saved)
    int curC = 0, curR = 0, topR = 0, leftC = 0, sel = 0;
};

class Desktop {
public:
    std::vector<std::unique_ptr<Frame>> frames;  // index = id
    std::vector<int> order;          // desktop frames, back to front
    std::string path;                // .FWX (UTF-8)
    bool dirty = false;

    Desktop();
    void clear();
    void sample();                   // the starter desktop
    Frame* get(int id);
    int create(int type, const std::string& label, int parent = -1);  // returns the id
    void remove(int id);             // with its outline entries
    int copy(int id);                // a duplicate next to it (top level)
    void toFront(int id);
    void toBack(int id);
    int find(const std::string& label) const;   // case-insensitive; -1
    std::vector<int> live() const;   // every frame not deleted
    std::string number(int id) const;   // outline number "2.1" (empty on the desktop)
    // graph data: the series values and the x labels from the source range
    bool graphData(const Frame& g, std::vector<std::vector<double>>& series, std::vector<std::string>& labels,
                   std::string& err);
    // files
    bool save(std::string& err);
    bool saveAs(const std::string& p, std::string& err);
    bool load(const std::string& p, std::string& err);
    // text of a frame for printing / export
    std::vector<std::string> printLines(int id, int width);
    std::string csv(int id);         // database or spreadsheet frame as CSV
};

std::string b64enc(const std::string& in);
std::string b64dec(const std::string& in);

}  // namespace fw
