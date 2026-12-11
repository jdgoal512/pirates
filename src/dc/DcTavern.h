#pragma once
#ifdef PIRATES_DC
// Director's Cut tavern news (the 2004 mod's tavern-news and barmaid sections).

// The log entry the tavern's opening line tells: the newest world news among the last 12 entries, or -1 for the
// original's pick (the newest entry).
int DcTavernNewsEntry();
// The barmaid leads with the most urgent world news she has not told yet ("'Have you heard - ...?'"): plague and fever
// first, then raids, then the Silver train / a top pirate sailing out / gold, then inland news. True if she told one.
bool DcBarmaidNews();
#endif
