//========================================================================================
//
//  Diagnostic log for the Untext plug-in.
//
//========================================================================================

#ifndef __UtxLog_h__
#define __UtxLog_h__

/** Appends a printf-style message to ~/Library/Logs/Untext.log. Logging is off
	until that file exists: create it to turn logging on, delete it to turn it off.
*/
void UtxLog(const char* format, ...);

/** @return kTrue if ~/Library/Logs/<name> exists. Used for switches while testing.
*/
bool16 UtxLogFlag(const char* name);

#endif // __UtxLog_h__
// End, UtxLog.h.
