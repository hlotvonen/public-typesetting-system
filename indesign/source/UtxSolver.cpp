//========================================================================================
//
//  Glue and pins → item positions: the C++ port of the demo's solver.js.
//
//========================================================================================

#include "UtxSolver.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace
{
	const double kEpsilon = 1e-6;

	/** A pin as a point of the line: key orders it along the line, pos is its
		natural x from the line's first item. */
	struct PinPoint
	{
		UtxPin pin;
		double key = 0.0;
		double pos = 0.0;
		/** For an item that is its own expansion, that expansion; else -1. */
		int within = -1;
	};

	/** An expansion in a segment: whole, or the half on one side of a pinned
		one. */
	struct Piece
	{
		enum Half { kWhole, kLeft, kRight };

		int i = 0;
		double f = 1.0;
		Half half = kWhole;
	};

	/** The expansions between two points. */
	struct Segment
	{
		double natural = 0.0;
		double glue = 0.0;
		double shrink = 0.0;
		double stretch = 0.0;
		/** Some expansion in it may stretch past its stretch. */
		bool soft = false;
		std::vector<Piece> pieces;
		/** How far it was changed (positive: stretched). */
		double diff = 0.0;
	};

	struct Model
	{
		const std::vector<UtxSolverItem>* items = nullptr;
		UtxSpan span;
		const std::vector<UtxExpansion>* expansions = nullptr;
		std::vector<double> itemX;
		std::vector<double> expansionX;
		std::map<int, std::vector<int>> byAfter;
		std::vector<int> inside;
		std::vector<std::vector<UtxExpansionPart>> parts;
		PinPoint start;
		PinPoint end;
		std::vector<double> shrink;
		std::vector<double> stretch;
		std::vector<bool> overstretch;
	};

	/** Changes to each expansion's left and right half. */
	struct Halves
	{
		std::vector<double> left;
		std::vector<double> right;
	};

	struct Layout
	{
		std::vector<double> xs;
		std::vector<double> widths;
		std::vector<std::vector<double>> parts;
		std::vector<Segment> segments;
		double unused = 0.0;
	};

	double Sign(double value)
	{
		return value > 0.0 ? 1.0 : (value < 0.0 ? -1.0 : 0.0);
	}

	/** TeX-style badness, 100 · |ratio|³, not capped at 10000 (see solver.js). */
	double Badness(const Segment& s)
	{
		if (std::abs(s.diff) < kEpsilon)
		{
			return 0.0;
		}
		const auto ratio = [&s](double limit) { return 100.0 * std::pow(std::abs(s.diff / limit), 3.0); };
		if (s.diff < 0.0)
		{
			return s.shrink > kEpsilon ? ratio(s.shrink) : 0.0;
		}
		if (s.stretch == kUtxInfinity)
		{
			return s.glue > kEpsilon ? ratio(s.glue) : 0.0;
		}
		if (s.stretch > kEpsilon)
		{
			return ratio(s.stretch);
		}
		return 10000.0 + (s.glue > kEpsilon ? ratio(s.glue) : 0.0);
	}

	/** TeX's fitness class, from the segment that went furthest. */
	int FitnessOf(const std::vector<Segment>& segments)
	{
		const Segment* worst = nullptr;
		for (const Segment& s : segments)
		{
			if (worst == nullptr || Badness(s) > Badness(*worst))
			{
				worst = &s;
			}
		}
		const double b = worst != nullptr ? Badness(*worst) : 0.0;
		if (b <= 12.0)
		{
			return 1;
		}
		if (worst->diff < 0.0)
		{
			return 0;
		}
		return b > 99.0 ? 3 : 2;
	}

	/** Places the items inside an expansion across width, in proportion to
		their widths, from x. Returns the x after it. */
	double Spread(const std::vector<UtxSolverItem>& items, const UtxExpansion& expansion, double x, double width, std::vector<double>& out)
	{
		double total = 0.0;
		for (int j = 1; j <= expansion.count; j++)
		{
			total += items[expansion.after + j].width;
		}
		for (int j = 1; j <= expansion.count; j++)
		{
			out[expansion.after + j] = x;
			x += total > 0.0 ? width * items[expansion.after + j].width / total : width / expansion.count;
		}
		return expansion.count == 0 ? x + width : x;
	}

	/** Lays the line out from 0 with each expansion at widthOf(index): the
		items' x into xs, each expansion's start into starts. */
	void Walk(const Model& model, const std::function<double(int)>& widthOf, std::vector<double>& xs, std::vector<double>& starts)
	{
		const std::vector<UtxSolverItem>& items = *model.items;
		xs.assign(items.size(), 0.0);
		starts.assign(model.expansions->size(), 0.0);
		double x = 0.0;
		for (int k = -1; k < static_cast<int>(items.size()); k++)
		{
			if (k >= 0 && model.inside[k] < 0)
			{
				xs[k] = x;
				x += items[k].width;
			}
			const auto found = model.byAfter.find(k);
			if (found == model.byAfter.end())
			{
				continue;
			}
			for (int e : found->second)
			{
				starts[e] = x;
				x = Spread(items, (*model.expansions)[e], x, widthOf(e), xs);
			}
		}
	}

	Model ModelOf(const UtxSolverLine& line)
	{
		Model model;
		model.items = &line.items;
		model.span = line.span;
		model.expansions = &line.expansions;
		const std::vector<UtxExpansion>& expansions = line.expansions;

		// Expansion indices by the item they follow, letterspacing (nothing
		// inside) before an expansion that holds the next items.
		for (int i = 0; i < static_cast<int>(expansions.size()); i++)
		{
			model.byAfter[expansions[i].after].push_back(i);
		}
		for (auto& entry : model.byAfter)
		{
			std::stable_sort(entry.second.begin(), entry.second.end(),
							 [&expansions](int a, int b) { return expansions[a].count < expansions[b].count; });
		}

		// For each item, the expansion it's inside, if any.
		model.inside.assign(line.items.size(), -1);
		for (int i = 0; i < static_cast<int>(expansions.size()); i++)
		{
			for (int j = 1; j <= expansions[i].count; j++)
			{
				model.inside[expansions[i].after + j] = i;
			}
		}

		// Natural x of each item and where each expansion starts.
		Walk(model, [&expansions](int e) { return expansions[e].natural; }, model.itemX, model.expansionX);

		// Each expansion's parts: the primary one and any more. An expansion
		// holding items can't shrink below zero.
		for (const UtxExpansion& e : expansions)
		{
			double room = e.count > 0 ? std::max(e.natural, 0.0) : kUtxInfinity;
			std::vector<UtxExpansionPart> list;
			UtxExpansionPart primary;
			primary.priority = e.priority;
			primary.shrink = e.shrink;
			primary.stretch = e.stretch;
			list.push_back(primary);
			list.insert(list.end(), e.more.begin(), e.more.end());
			double shrink = 0.0;
			double stretch = 0.0;
			for (UtxExpansionPart& part : list)
			{
				part.shrink = std::min(std::max(part.shrink, 0.0), room);
				room -= part.shrink;
				part.stretch = std::max(part.stretch, 0.0);
				shrink += part.shrink;
				stretch += part.stretch;
			}
			model.parts.push_back(list);
			model.shrink.push_back(shrink);
			model.stretch.push_back(stretch);
			model.overstretch.push_back(e.overstretch);
		}

		model.start.pin.at = UtxPin::kStart;
		model.start.key = -1.0;
		model.start.pos = 0.0;
		model.end.pin.at = UtxPin::kEnd;
		model.end.key = static_cast<double>(line.items.size());
		model.end.pos = line.naturalWidth;
		return model;
	}

	/** The pin as a point, or false for a pin to nothing. */
	bool PointOf(const Model& model, const UtxPin& pin, PinPoint& point)
	{
		const std::vector<UtxSolverItem>& items = *model.items;
		const std::vector<UtxExpansion>& expansions = *model.expansions;
		switch (pin.at)
		{
			case UtxPin::kStart:
				point = model.start;
				break;
			case UtxPin::kEnd:
				point = model.end;
				break;
			case UtxPin::kExpansion:
			{
				const int i = pin.index;
				if (i < 0 || i >= static_cast<int>(expansions.size()))
				{
					return false;
				}
				point.key = UtxExpansionKey(expansions[i]);
				point.pos = model.expansionX[i] + expansions[i].natural / 2.0;
				break;
			}
			case UtxPin::kItem:
			{
				const int k = pin.index;
				if (k < 0 || k >= static_cast<int>(items.size()) || items[k].isSpace)
				{
					return false;
				}
				// A glyph that is its own expansion (scaled) is pinned by that
				// expansion's center.
				const int e = model.inside[k];
				if (e >= 0)
				{
					point.key = UtxExpansionKey(expansions[e]);
					point.pos = model.expansionX[e] + expansions[e].natural / 2.0;
					point.within = e;
				}
				else
				{
					point.key = k;
					point.pos = model.itemX[k] + items[k].width / 2.0;
				}
				break;
			}
			default:
				return false;
		}
		point.pin = pin;
		return true;
	}

	std::vector<PinPoint> PointsOf(const Model& model, const std::vector<UtxPin>& pins)
	{
		std::vector<PinPoint> points;
		for (const UtxPin& pin : pins)
		{
			PinPoint point;
			if (PointOf(model, pin, point))
			{
				points.push_back(point);
			}
		}
		return points;
	}

	std::vector<PinPoint> Sorted(std::vector<PinPoint> points)
	{
		std::stable_sort(points.begin(), points.end(), [](const PinPoint& p, const PinPoint& q)
		{
			return p.key != q.key ? p.key < q.key : p.pos < q.pos;
		});
		return points;
	}

	/** Expansions between points a and b: whole ones strictly between, half of
		a pinned one at either end. */
	Segment SegmentOf(const Model& model, const PinPoint& a, const PinPoint& b)
	{
		Segment s;
		const std::vector<UtxExpansion>& expansions = *model.expansions;
		for (int i = 0; i < static_cast<int>(expansions.size()); i++)
		{
			const double key = UtxExpansionKey(expansions[i]);
			if (key < a.key || key > b.key)
			{
				continue;
			}
			Piece piece;
			piece.i = i;
			if (key == a.key)
			{
				piece.f = 0.5;
				piece.half = Piece::kRight;
			}
			else if (key == b.key)
			{
				piece.f = 0.5;
				piece.half = Piece::kLeft;
			}
			s.pieces.push_back(piece);
		}
		for (const Piece& piece : s.pieces)
		{
			s.glue += expansions[piece.i].natural * piece.f;
			s.shrink += model.shrink[piece.i] * piece.f;
			s.stretch += model.stretch[piece.i] * piece.f;
			s.soft = s.soft || model.overstretch[piece.i];
		}
		s.natural = b.pos - a.pos;
		return s;
	}

	/** Can all pins be met, with the line inside its span and no expansion
		past its shrink or stretch? */
	bool Check(const Model& model, const std::vector<PinPoint>& pins)
	{
		const UtxSpan& span = model.span;
		const std::vector<PinPoint> points = Sorted(pins);
		if (points.empty())
		{
			const Segment whole = SegmentOf(model, model.start, model.end);
			return whole.natural - whole.shrink <= span.x1 - span.x0 + kEpsilon;
		}
		for (size_t n = 1; n < points.size(); n++)
		{
			const PinPoint& a = points[n - 1];
			const PinPoint& b = points[n];
			if (a.pin.SamePoint(b.pin))
			{
				if (std::abs(a.pin.x - b.pin.x) > kEpsilon)
				{
					return false;
				}
				continue;
			}
			const Segment s = SegmentOf(model, a, b);
			const double length = b.pin.x - a.pin.x;
			const double longest = s.soft ? kUtxInfinity : s.natural + s.stretch;
			if (length < s.natural - s.shrink - kEpsilon || length > longest + kEpsilon)
			{
				return false;
			}
		}
		const PinPoint& first = points.front();
		const PinPoint& last = points.back();
		const Segment left = SegmentOf(model, model.start, first);
		const Segment right = SegmentOf(model, last, model.end);
		return first.pin.x - (left.natural - left.shrink) >= span.x0 - kEpsilon
			&& last.pin.x + (right.natural - right.shrink) <= span.x1 + kEpsilon;
	}

	struct Share
	{
		Piece piece;
		int i = 0;
		int p = 0;
		double priority = 0.0;
		double shrink = 0.0;
		double stretch = 0.0;
		double delta = 0.0;
	};

	/** amount shared by weights, or false if they have no total. */
	bool Proportional(const std::vector<double>& weights, double amount, std::vector<double>& out)
	{
		double total = 0.0;
		for (double w : weights)
		{
			total += w;
		}
		if (total <= 0.0)
		{
			return false;
		}
		out.clear();
		for (double w : weights)
		{
			out.push_back(amount * w / total);
		}
		return true;
	}

	/** How a change of diff is shared among the parts of a segment's pieces,
		or false if none can take it. Lower priorities take it first, each in
		proportion to its parts' shrink or stretch. */
	bool Shares(const Model& model, const Segment& s, double diff, std::vector<Share>& parts)
	{
		const std::vector<UtxExpansion>& expansions = *model.expansions;
		parts.clear();
		for (const Piece& piece : s.pieces)
		{
			const std::vector<UtxExpansionPart>& list = model.parts[piece.i];
			for (int p = 0; p < static_cast<int>(list.size()); p++)
			{
				Share part;
				part.piece = piece;
				part.i = piece.i;
				part.p = p;
				part.priority = list[p].priority;
				part.shrink = list[p].shrink * piece.f;
				part.stretch = list[p].stretch * piece.f;
				parts.push_back(part);
			}
		}

		const auto share = [&parts](const std::vector<int>& list, const std::vector<double>& weights, double amount)
		{
			std::vector<double> deltas;
			if (!Proportional(weights, amount, deltas))
			{
				return false;
			}
			for (size_t n = 0; n < list.size(); n++)
			{
				parts[list[n]].delta += deltas[n];
			}
			return true;
		};
		const auto weightsOf = [&parts](const std::vector<int>& list, const std::function<double(const Share&)>& amountOf)
		{
			std::vector<double> weights;
			for (int n : list)
			{
				weights.push_back(amountOf(parts[n]));
			}
			return weights;
		};
		const auto byPriority = [&](const std::function<double(const Share&)>& amountOf)
		{
			double remaining = diff;
			std::set<double> priorities;
			for (const Share& part : parts)
			{
				priorities.insert(part.priority);
			}
			for (double priority : priorities)
			{
				if (std::abs(remaining) < kEpsilon)
				{
					break;
				}
				std::vector<int> level;
				for (int n = 0; n < static_cast<int>(parts.size()); n++)
				{
					if (parts[n].priority == priority)
					{
						level.push_back(n);
					}
				}
				const std::vector<double> weights = weightsOf(level, amountOf);
				double capacity = 0.0;
				for (double w : weights)
				{
					capacity += w;
				}
				const double take = Sign(remaining) * std::min(std::abs(remaining), capacity);
				if (take != 0.0 && share(level, weights, take))
				{
					remaining -= take;
				}
			}
			return remaining;
		};

		std::vector<int> all;
		for (int n = 0; n < static_cast<int>(parts.size()); n++)
		{
			all.push_back(n);
		}
		const auto shrinkOf = [](const Share& part) { return part.shrink; };
		const auto stretchOf = [](const Share& part) { return part.stretch; };

		// Expansions that gather (the Kashida modifier's Lengthen): the last
		// of them in the text takes all the segment's stretch, what it and
		// everything else might have taken. The line costs as if it hadn't.
		if (diff > 0.0)
		{
			int last = -1;
			for (int n = 0; n < static_cast<int>(parts.size()); n++)
			{
				const UtxExpansion& e = expansions[parts[n].i];
				if (parts[n].p == 0 && e.gather && (last < 0 || e.charIndex >= expansions[parts[last].i].charIndex))
				{
					last = n;
				}
			}
			if (last >= 0)
			{
				parts[last].delta = diff;
				const Share gathered = parts[last];
				parts.assign(1, gathered);
				return true;
			}
		}

		if (diff < 0.0)
		{
			const double remaining = byPriority(shrinkOf);
			// Past every shrink: only an overflowing line, set fully shrunk.
			if (std::abs(remaining) > kEpsilon)
			{
				share(all, weightsOf(all, shrinkOf), remaining);
			}
		}
		else if (s.stretch == kUtxInfinity)
		{
			// Infinite stretch is taken by the lowest priority that has it,
			// shared by natural width, or equally if those expansions have
			// none (letterspacing).
			double lowest = kUtxInfinity;
			for (const Share& part : parts)
			{
				if (part.stretch == kUtxInfinity)
				{
					lowest = std::min(lowest, part.priority);
				}
			}
			std::vector<int> infinite;
			std::vector<double> natural;
			std::vector<double> equal;
			bool anyNatural = false;
			for (int n = 0; n < static_cast<int>(parts.size()); n++)
			{
				if (parts[n].stretch == kUtxInfinity && parts[n].priority == lowest)
				{
					infinite.push_back(n);
					natural.push_back(expansions[parts[n].i].natural * parts[n].piece.f);
					equal.push_back(parts[n].piece.f);
					anyNatural = anyNatural || natural.back() > 0.0;
				}
			}
			if (!share(infinite, anyNatural ? natural : equal, diff))
			{
				return false;
			}
		}
		else
		{
			const double remaining = byPriority(stretchOf);
			if (remaining > kEpsilon)
			{
				// Past the stretch, as TeX's glue goes: the expansions that may
				// overstretch share the rest by their stretch, or by natural
				// width if they have none. Without any, it's shared by stretch
				// regardless.
				std::vector<int> soft;
				for (int n = 0; n < static_cast<int>(parts.size()); n++)
				{
					if (parts[n].p == 0 && model.overstretch[parts[n].i])
					{
						soft.push_back(n);
					}
				}
				const std::vector<int>& target = soft.empty() ? all : soft;
				std::vector<double> stretch;
				std::vector<double> natural;
				bool anyStretch = false;
				for (int n : target)
				{
					stretch.push_back(model.stretch[parts[n].i] * parts[n].piece.f);
					natural.push_back(expansions[parts[n].i].natural * parts[n].piece.f);
					anyStretch = anyStretch || stretch.back() > 0.0;
				}
				if (!share(target, anyStretch ? stretch : natural, remaining))
				{
					return false;
				}
			}
		}
		for (const Share& part : parts)
		{
			if (part.delta != 0.0)
			{
				return true;
			}
		}
		return false;
	}

	/** Changes the expansions between points a and b by diff (positive:
		stretch), writing each expansion's change to its halves and each
		part's change to partDeltas. */
	Segment Distribute(const Model& model, const PinPoint& a, const PinPoint& b, double diff, Halves& halves, std::vector<std::vector<double>>& partDeltas)
	{
		Segment s = SegmentOf(model, a, b);
		s.diff = 0.0;
		if (std::abs(diff) < kEpsilon)
		{
			return s;
		}
		std::vector<Share> parts;
		if (!Shares(model, s, diff, parts))
		{
			return s;
		}
		for (const Share& part : parts)
		{
			partDeltas[part.i][part.p] += part.delta;
			if (part.piece.half == Piece::kWhole)
			{
				halves.left[part.i] += part.delta / 2.0;
				halves.right[part.i] += part.delta / 2.0;
			}
			else if (part.piece.half == Piece::kLeft)
			{
				halves.left[part.i] += part.delta;
			}
			else
			{
				halves.right[part.i] += part.delta;
			}
		}
		s.diff = diff;
		return s;
	}

	Layout LayoutOf(const Model& model, const std::vector<PinPoint>& points, double align)
	{
		const std::vector<UtxSolverItem>& items = *model.items;
		const std::vector<UtxExpansion>& expansions = *model.expansions;
		const UtxSpan& span = model.span;
		Layout layout;
		Halves halves;
		halves.left.assign(expansions.size(), 0.0);
		halves.right.assign(expansions.size(), 0.0);
		for (const std::vector<UtxExpansionPart>& list : model.parts)
		{
			layout.parts.push_back(std::vector<double>(list.size(), 0.0));
		}
		const double width = span.x1 - span.x0;

		PinPoint anchor; // a point, and the x it goes to in anchor.pin.x
		if (points.empty())
		{
			const Segment whole = SegmentOf(model, model.start, model.end);
			const double length = std::max(std::min(whole.natural, width), whole.natural - whole.shrink);
			layout.segments.push_back(Distribute(model, model.start, model.end, length - whole.natural, halves, layout.parts));
			anchor = model.start;
			anchor.pin.x = span.x0 + std::min(std::max(align, 0.0), 1.0) * std::max(width - length, 0.0);
			layout.unused = std::max(width - length, 0.0);
		}
		else
		{
			const PinPoint& first = points.front();
			const PinPoint& last = points.back();
			double leftLength = 0.0;
			if (first.pin.at != UtxPin::kStart)
			{
				const Segment left = SegmentOf(model, model.start, first);
				const double overflow = span.x0 - (first.pin.x - left.natural);
				const Segment s = Distribute(model, model.start, first, -std::max(0.0, std::min(overflow, left.shrink)), halves, layout.parts);
				layout.segments.push_back(s);
				leftLength = left.natural + s.diff;
			}
			for (size_t n = 1; n < points.size(); n++)
			{
				const PinPoint& a = points[n - 1];
				const PinPoint& b = points[n];
				if (a.pin.SamePoint(b.pin))
				{
					continue;
				}
				const Segment s = SegmentOf(model, a, b);
				layout.segments.push_back(Distribute(model, a, b, b.pin.x - a.pin.x - s.natural, halves, layout.parts));
			}
			double rightLength = 0.0;
			if (last.pin.at != UtxPin::kEnd)
			{
				const Segment right = SegmentOf(model, last, model.end);
				const double overflow = last.pin.x + right.natural - span.x1;
				const Segment s = Distribute(model, last, model.end, -std::max(0.0, std::min(overflow, right.shrink)), halves, layout.parts);
				layout.segments.push_back(s);
				rightLength = right.natural + s.diff;
			}
			anchor = first;
			layout.unused = std::max(first.pin.x - leftLength - span.x0, 0.0) + std::max(span.x1 - last.pin.x - rightLength, 0.0);
		}

		// Positions relative to the first item, then shifted onto the anchor.
		for (size_t i = 0; i < expansions.size(); i++)
		{
			layout.widths.push_back(expansions[i].natural + halves.left[i] + halves.right[i]);
		}
		std::vector<double> rel;
		std::vector<double> starts;
		Walk(model, [&layout](int e) { return layout.widths[e]; }, rel, starts);
		const auto centerOf = [&](int e) { return starts[e] + expansions[e].natural / 2.0 + halves.left[e]; };

		// Where the anchor point ended up, relative to the first item.
		double anchorX = 0.0;
		if (anchor.pin.at == UtxPin::kExpansion)
		{
			anchorX = centerOf(anchor.pin.index);
		}
		else if (anchor.pin.at == UtxPin::kItem)
		{
			anchorX = anchor.within >= 0 ? centerOf(anchor.within) : rel[anchor.pin.index] + items[anchor.pin.index].width / 2.0;
		}
		else if (anchor.pin.at == UtxPin::kEnd)
		{
			int lastVisible = static_cast<int>(items.size()) - 1;
			while (lastVisible >= 0 && items[lastVisible].isSpace)
			{
				lastVisible--;
			}
			if (lastVisible >= 0)
			{
				const int e = model.inside[lastVisible];
				anchorX = e >= 0 ? starts[e] + layout.widths[e] : rel[lastVisible] + items[lastVisible].width;
			}
		}

		const double shift = anchor.pin.x - anchorX;
		for (double value : rel)
		{
			layout.xs.push_back(value + shift);
		}
		return layout;
	}

	/** The cost of `unused` room in a ragged line: the usual, up to 10000, or
		from a target a modifier set (100 at the room between it and a wider
		zone); plus, past a zone a modifier set, 100 · (past / zone)³, or past
		a zone of 0, 10000 and the usual cost of the room past it. What a zone
		or target adds isn't capped, so the paragraph composer can still tell
		a line just past its zone from one far past it. */
	/** What dropping a group's preferred pins costs: the highest of their
		dropCosts, kUtxDroppedPenalty for a pin without one. */
	double DropCostOf(const UtxPinGroup& group)
	{
		double cost = 0.0;
		for (const UtxPin& pin : group)
		{
			if (!pin.required)
			{
				cost = std::max(cost, std::isfinite(pin.dropCost) ? std::max(pin.dropCost, 0.0) : kUtxDroppedPenalty);
			}
		}
		return cost;
	}

	double RaggedCost(double unused, double width, double zone, double target)
	{
		const auto usual = [&](double room) { return 100.0 * std::pow(room / (kUtxRagZone * width), 3.0); };
		const bool targeted = std::isfinite(target) && target > 0.0;
		double cost = targeted
			? 100.0 * std::pow(std::fabs(unused - target) / (zone > target ? zone - target : kUtxRagZone * width), 3.0)
			: std::min(usual(unused), 10000.0);
		const double past = std::isfinite(zone) ? unused - std::max(zone, 0.0) : 0.0;
		if (past > kEpsilon)
		{
			cost += zone > kEpsilon ? 100.0 * std::pow(past / zone, 3.0) : 10000.0 + usual(past);
		}
		return cost;
	}
}

bool UtxPin::SamePoint(const UtxPin& other) const
{
	if (at != other.at)
	{
		return false;
	}
	return at == kStart || at == kEnd || index == other.index;
}

std::vector<UtxExpansion> UtxFindExpansions(const std::vector<UtxSolverItem>& items, double desired)
{
	const int count = static_cast<int>(items.size());
	int first = 0;
	while (first < count && items[first].isSpace)
	{
		first++;
	}
	int last = count - 1;
	while (last >= 0 && items[last].isSpace)
	{
		last--;
	}

	std::vector<UtxExpansion> expansions;
	for (int i = first + 1; i < last; i++)
	{
		if (!items[i].isSpace)
		{
			continue;
		}
		int end = i;
		while (items[end + 1].isSpace)
		{
			end++;
		}
		double natural = 0.0;
		for (int k = i; k <= end; k++)
		{
			natural += items[k].width;
		}
		UtxExpansion expansion;
		expansion.after = i - 1;
		expansion.count = end - i + 1;
		expansion.kind = UtxExpansion::kSpace;
		expansion.natural = natural * desired;
		expansions.push_back(expansion);
		i = end;
	}
	return expansions;
}

double UtxExpansionKey(const UtxExpansion& expansion)
{
	return expansion.after + (expansion.count + 1) / 2.0;
}

UtxSolution UtxSolve(const UtxSolverLine& line, const std::vector<UtxPinGroup>& groups, bool isLastLine)
{
	const Model model = ModelOf(line);

	std::vector<UtxPin> required;
	for (const UtxPinGroup& group : groups)
	{
		for (const UtxPin& pin : group)
		{
			if (pin.required)
			{
				required.push_back(pin);
			}
		}
	}
	std::vector<PinPoint> kept = PointsOf(model, required);
	std::vector<PinPoint> dropped;
	double droppedCost = 0.0;
	const bool feasible = Check(model, kept);
	if (feasible)
	{
		for (const UtxPinGroup& group : groups)
		{
			std::vector<UtxPin> pins;
			for (const UtxPin& pin : group)
			{
				if (!pin.required)
				{
					pins.push_back(pin);
				}
			}
			const std::vector<PinPoint> preferred = PointsOf(model, pins);
			if (preferred.empty())
			{
				continue;
			}
			std::vector<PinPoint> trial = kept;
			trial.insert(trial.end(), preferred.begin(), preferred.end());
			if (!Check(model, trial))
			{
				dropped.insert(dropped.end(), preferred.begin(), preferred.end());
				droppedCost += DropCostOf(group);
				continue;
			}
			const std::vector<PinPoint> before = kept;
			for (const PinPoint& point : preferred)
			{
				const bool isNew = std::none_of(before.begin(), before.end(), [&point](const PinPoint& k)
				{
					return k.pin.SamePoint(point.pin) && std::abs(k.pin.x - point.pin.x) <= kEpsilon;
				});
				if (isNew)
				{
					kept.push_back(point);
				}
			}
		}
	}
	else
	{
		kept.clear();
	}

	const Layout layout = LayoutOf(model, Sorted(kept), line.align);

	UtxSolution solution;
	solution.feasible = feasible;
	solution.xs = layout.xs;
	solution.widths = layout.widths;
	solution.parts = layout.parts;
	for (const PinPoint& point : kept)
	{
		solution.kept.push_back(point.pin);
	}
	for (const PinPoint& point : dropped)
	{
		solution.dropped.push_back(point.pin);
	}
	for (const Segment& s : layout.segments)
	{
		if (s.glue > kEpsilon)
		{
			solution.ratios.push_back((s.glue + s.diff) / s.glue);
		}
	}

	const double width = line.span.x1 - line.span.x0;
	double glue = 0.0;
	for (const Segment& s : layout.segments)
	{
		glue += Badness(s);
	}
	const double ragged = (isLastLine && !line.ragLastLine) || width <= 0.0 ? 0.0 : RaggedCost(layout.unused, width, line.ragZone, line.ragTarget);
	solution.cost.total = glue + ragged + droppedCost;
	solution.cost.glue = glue;
	solution.cost.ragged = ragged;
	solution.cost.dropped = droppedCost;
	solution.fitness = FitnessOf(layout.segments);
	return solution;
}

void UtxSums::Add(const UtxSums& other, double f)
{
	natural += other.natural * f;
	held += other.held * f;
	shrink += other.shrink * f;
	stretch += other.stretch * f;
	infinite += other.infinite * f;
	soft += other.soft * f;
	softNatural += other.softNatural * f;
	softStretch += other.softStretch * f;
	gather += other.gather * f;
	rawShrink += other.rawShrink * f;
	rawStretch += other.rawStretch * f;
}

UtxSums UtxSums::Less(const UtxSums& other) const
{
	UtxSums sums = *this;
	sums.Add(other, -1.0);
	return sums;
}

UtxSums UtxSumsOf(const UtxExpansion& e, double held)
{
	// As ModelOf makes an expansion's parts.
	UtxSums sums;
	sums.natural = e.natural;
	sums.held = held;
	double room = e.count > 0 ? std::max(e.natural, 0.0) : kUtxInfinity;
	double stretch = 0.0; // the model's, for overstretch's shares
	const auto add = [&](double partShrink, double partStretch)
	{
		const double shrink = std::min(std::max(partShrink, 0.0), room);
		room -= shrink;
		sums.shrink += shrink;
		const double s = std::max(partStretch, 0.0);
		if (s == kUtxInfinity)
		{
			sums.infinite = 1.0;
		}
		else
		{
			sums.stretch += s;
			stretch += s;
		}
		sums.rawShrink += partShrink;
		if (partStretch != kUtxInfinity)
		{
			sums.rawStretch += partStretch;
		}
	};
	add(e.shrink, e.stretch);
	for (const UtxExpansionPart& part : e.more)
	{
		add(part.shrink, part.stretch);
	}
	if (e.overstretch)
	{
		sums.soft = 1.0;
		sums.softNatural = e.natural;
		sums.softStretch = stretch;
	}
	sums.gather = e.gather ? 1.0 : 0.0;
	return sums;
}

namespace
{
	/** A pin as a point of a line known by its sums: id is -1 for its start,
		-2 for its end. */
	struct SumsPoint
	{
		UtxPin pin;
		int id = 0;
		double key = 0.0;
		double pos = 0.0;
		UtxSums sums;
	};

	/** SegmentOf, from the sums at a to those at b, natural long. */
	Segment SegmentOfSums(const UtxSums& a, const UtxSums& b, double natural)
	{
		Segment s;
		s.natural = natural;
		s.glue = b.natural - a.natural;
		s.shrink = b.shrink - a.shrink;
		s.stretch = b.infinite - a.infinite > 0.0 ? kUtxInfinity : b.stretch - a.stretch;
		s.soft = b.soft - a.soft > 0.0;
		return s;
	}

	Segment SegmentOfSums(const SumsPoint& a, const SumsPoint& b)
	{
		return SegmentOfSums(a.sums, b.sums, b.pos - a.pos);
	}

	/** Distribute's segment, from a to b, gone diff if Shares would share it,
		as Shares decides that from the parts. */
	Segment DistributeSums(const SumsPoint& a, const SumsPoint& b, double diff)
	{
		Segment s = SegmentOfSums(a, b);
		if (std::abs(diff) < kEpsilon)
		{
			return s;
		}
		bool takes = false;
		if (diff < 0.0)
		{
			takes = s.shrink > 0.0;
		}
		else if (b.sums.gather - a.sums.gather > 0.0 || s.stretch == kUtxInfinity)
		{
			takes = true;
		}
		else if (diff - s.stretch <= kEpsilon)
		{
			takes = s.stretch > 0.0; // the stretch takes it all, by priority
		}
		else if (s.soft)
		{
			// Past the stretch: those that may overstretch, by their stretch
			// or natural width, which must add up to something.
			takes = b.sums.softStretch - a.sums.softStretch > 0.0 || b.sums.softNatural - a.sums.softNatural > 0.0;
		}
		else
		{
			takes = s.stretch > 0.0 || s.glue > 0.0;
		}
		if (takes)
		{
			s.diff = diff;
		}
		return s;
	}

	std::vector<SumsPoint> SortedSums(std::vector<SumsPoint> points)
	{
		std::stable_sort(points.begin(), points.end(), [](const SumsPoint& p, const SumsPoint& q)
		{
			return p.key != q.key ? p.key < q.key : p.pos < q.pos;
		});
		return points;
	}

	/** Check, on sums. */
	bool CheckSums(const SumsPoint& start, const SumsPoint& end, const UtxSpan& span, const std::vector<SumsPoint>& pins)
	{
		const std::vector<SumsPoint> points = SortedSums(pins);
		if (points.empty())
		{
			const Segment whole = SegmentOfSums(start, end);
			return whole.natural - whole.shrink <= span.x1 - span.x0 + kEpsilon;
		}
		for (size_t n = 1; n < points.size(); n++)
		{
			const SumsPoint& a = points[n - 1];
			const SumsPoint& b = points[n];
			if (a.id == b.id)
			{
				if (std::abs(a.pin.x - b.pin.x) > kEpsilon)
				{
					return false;
				}
				continue;
			}
			const Segment s = SegmentOfSums(a, b);
			const double length = b.pin.x - a.pin.x;
			const double longest = s.soft ? kUtxInfinity : s.natural + s.stretch;
			if (length < s.natural - s.shrink - kEpsilon || length > longest + kEpsilon)
			{
				return false;
			}
		}
		const SumsPoint& first = points.front();
		const SumsPoint& last = points.back();
		const Segment left = SegmentOfSums(start, first);
		const Segment right = SegmentOfSums(last, end);
		return first.pin.x - (left.natural - left.shrink) >= span.x0 - kEpsilon
			&& last.pin.x + (right.natural - right.shrink) <= span.x1 + kEpsilon;
	}
}

UtxSolution UtxSolveSums(const UtxSums& total, double natural, const std::vector<UtxPinGroup>& groups,
						 const std::function<bool(const UtxPin& pin, UtxSumsPoint& point)>& pointOf,
						 const UtxSolverLine& line, bool isLastLine)
{
	const UtxSpan& span = line.span;
	SumsPoint start;
	start.pin.at = UtxPin::kStart;
	start.id = -1;
	start.key = -kUtxInfinity;
	SumsPoint end;
	end.pin.at = UtxPin::kEnd;
	end.id = -2;
	end.key = kUtxInfinity;
	end.pos = natural;
	end.sums = total;
	// A group's required pins, or its preferred ones, as points, as PointsOf.
	const auto points = [&](const UtxPinGroup& group, bool required)
	{
		std::vector<SumsPoint> list;
		for (const UtxPin& pin : group)
		{
			if (pin.required != required)
			{
				continue;
			}
			SumsPoint point;
			if (pin.at == UtxPin::kStart)
			{
				point = start;
			}
			else if (pin.at == UtxPin::kEnd)
			{
				point = end;
			}
			else
			{
				UtxSumsPoint at;
				if (!pointOf(pin, at))
				{
					continue;
				}
				point.id = at.id;
				point.key = at.key;
				point.pos = at.pos;
				point.sums = at.sums;
			}
			point.pin = pin;
			list.push_back(point);
		}
		return list;
	};

	std::vector<SumsPoint> kept;
	for (const UtxPinGroup& group : groups)
	{
		const std::vector<SumsPoint> required = points(group, true);
		kept.insert(kept.end(), required.begin(), required.end());
	}
	std::vector<UtxPin> dropped;
	double droppedCost = 0.0;
	const bool feasible = CheckSums(start, end, span, kept);
	if (feasible)
	{
		for (const UtxPinGroup& group : groups)
		{
			const std::vector<SumsPoint> preferred = points(group, false);
			if (preferred.empty())
			{
				continue;
			}
			std::vector<SumsPoint> trial = kept;
			trial.insert(trial.end(), preferred.begin(), preferred.end());
			if (!CheckSums(start, end, span, trial))
			{
				for (const SumsPoint& point : preferred)
				{
					dropped.push_back(point.pin);
				}
				droppedCost += DropCostOf(group);
				continue;
			}
			const std::vector<SumsPoint> before = kept;
			for (const SumsPoint& point : preferred)
			{
				const bool isNew = std::none_of(before.begin(), before.end(), [&point](const SumsPoint& k)
				{
					return k.id == point.id && std::abs(k.pin.x - point.pin.x) <= kEpsilon;
				});
				if (isNew)
				{
					kept.push_back(point);
				}
			}
		}
	}
	else
	{
		kept.clear();
	}

	// LayoutOf, costs only.
	const std::vector<SumsPoint> sorted = SortedSums(kept);
	const double width = span.x1 - span.x0;
	std::vector<Segment> segments;
	double unused = 0.0;
	if (sorted.empty())
	{
		const Segment whole = SegmentOfSums(start, end);
		const double length = std::max(std::min(whole.natural, width), whole.natural - whole.shrink);
		segments.push_back(DistributeSums(start, end, length - whole.natural));
		unused = std::max(width - length, 0.0);
	}
	else
	{
		const SumsPoint& first = sorted.front();
		const SumsPoint& last = sorted.back();
		double leftLength = 0.0;
		if (first.pin.at != UtxPin::kStart)
		{
			const Segment left = SegmentOfSums(start, first);
			const double overflow = span.x0 - (first.pin.x - left.natural);
			const Segment s = DistributeSums(start, first, -std::max(0.0, std::min(overflow, left.shrink)));
			segments.push_back(s);
			leftLength = left.natural + s.diff;
		}
		for (size_t n = 1; n < sorted.size(); n++)
		{
			const SumsPoint& a = sorted[n - 1];
			const SumsPoint& b = sorted[n];
			if (a.id == b.id)
			{
				continue;
			}
			const Segment s = SegmentOfSums(a, b);
			segments.push_back(DistributeSums(a, b, b.pin.x - a.pin.x - s.natural));
		}
		double rightLength = 0.0;
		if (last.pin.at != UtxPin::kEnd)
		{
			const Segment right = SegmentOfSums(last, end);
			const double overflow = last.pin.x + right.natural - span.x1;
			const Segment s = DistributeSums(last, end, -std::max(0.0, std::min(overflow, right.shrink)));
			segments.push_back(s);
			rightLength = right.natural + s.diff;
		}
		unused = std::max(first.pin.x - leftLength - span.x0, 0.0) + std::max(span.x1 - last.pin.x - rightLength, 0.0);
	}

	UtxSolution solution;
	solution.feasible = feasible;
	for (const SumsPoint& point : kept)
	{
		solution.kept.push_back(point.pin);
	}
	solution.dropped = dropped;
	double glue = 0.0;
	for (const Segment& s : segments)
	{
		glue += Badness(s);
		if (s.glue > kEpsilon)
		{
			solution.ratios.push_back((s.glue + s.diff) / s.glue);
		}
	}
	const double ragged = (isLastLine && !line.ragLastLine) || width <= 0.0 ? 0.0 : RaggedCost(unused, width, line.ragZone, line.ragTarget);
	solution.cost.total = glue + ragged + droppedCost;
	solution.cost.glue = glue;
	solution.cost.ragged = ragged;
	solution.cost.dropped = droppedCost;
	solution.fitness = FitnessOf(segments);
	return solution;
}

// End, UtxSolver.cpp.
