
// ---------------------------------------------------------------------------
// Simulator hooks. sim/run.sh appends this to its private copy of main.cpp so
// the test script can see UI state; none of it is part of the firmware.
// ---------------------------------------------------------------------------
int simScreen() { return (int)screen; }  // 0 reader, 1 list, 2 Wi-Fi
bool simPlaying() { return playing; }
const char* simListTitle() { return listTitle.c_str(); }
int simRowCount() { return (int)rows.size(); }
// Top edge (screen y) of the first row whose label starts with `prefix`, or -10000.
int simRowTop(const char* prefix) {
  for (size_t i = 0; i < rows.size(); i++)
    if (!strncmp(rows[i].l.c_str(), prefix, strlen(prefix))) return HEADER_H + (int)i * rowH() - scrollPx;
  return -10000;
}
const char* simSelLabel() { return sel >= 0 && sel < (int)rows.size() ? rows[sel].l.c_str() : ""; }
int simMaxScroll() { return maxScroll(); }
