//========================================================================================
//
//  The panels' modifier rows: an InDesign tree view, scrolled by it, with a
//  node for each row of the stack.
//
//========================================================================================

#ifndef __PtsRowsTree_h__
#define __PtsRowsTree_h__

#include <string>
#include <vector>

#include "IPMUnknown.h"
#include "IPMStream.h"
#include "NodeID.h"

#include "PtsID.h"

/** A row as its node widget shows it. */
struct PtsRowShown
{
	std::string name;
	bool enabled = true;
};

/** The rows a tree view of rows shows (kPtsRowsTreeWidgetBoss): set by
	PtsStackView, read by the tree's adapter and widget manager. */
class IPtsRowsData : public IPMUnknown
{
public:
	enum { kDefaultIID = IID_IPTSROWSDATA };

	virtual void Set(const std::vector<PtsRowShown>& rows) = 0;
	virtual const std::vector<PtsRowShown>& Get() const = 0;
};

/** A click on a row's control, which the tree view tells its observers as
	kPtsRowActionMessage, protocol IID_IPTSROWACTION: its row, the
	control's widget ID (kPtsRowCheckWidgetID, kPtsRowUpWidgetID,
	kPtsRowDownWidgetID or kPtsRowRemoveWidgetID) and, for the checkbox,
	whether it is now on. */
struct PtsRowAction
{
	int row = -1;
	WidgetID control = kInvalidWidgetID;
	bool on = false;
};

/** A node of the tree view: a row of the stack, by its index; the root is -1. */
class PtsRowNodeID : public NodeIDClass
{
public:
	enum { kNodeType = kPtsRowsTreeWidgetBoss };

	static NodeID_rv Create(int row) { return new PtsRowNodeID(row); }
	virtual ~PtsRowNodeID() {}

	virtual NodeType GetNodeType() const { return kNodeType; }
	virtual int32 Compare(const NodeIDClass* other) const;
	virtual NodeIDClass* Clone() const { return new PtsRowNodeID(fRow); }
	virtual void Read(IPMStream* stream) { stream->XferInt32(fRow); }
	virtual void Write(IPMStream* stream) const
	{
		int32 row = fRow;
		stream->XferInt32(row);
	}

	int Row() const { return fRow; }

private:
	explicit PtsRowNodeID(int row) : fRow(row) {}
	int32 fRow;
};

#endif // __PtsRowsTree_h__
// End, PtsRowsTree.h.
