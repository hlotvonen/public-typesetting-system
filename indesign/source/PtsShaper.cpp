//========================================================================================
//
//  Shaping with HarfBuzz, InDesign's own, for text in scripts that need it.
//
//========================================================================================

#include "PtsShaper.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <mutex>

#include "hb.h"

namespace
{
	/** HarfBuzz's functions, as InDesign's WRServices exports them. */
	struct HarfBuzz
	{
		bool loaded = false;
		decltype(&hb_blob_create_from_file) blob_create_from_file = nullptr;
		decltype(&hb_blob_destroy) blob_destroy = nullptr;
		decltype(&hb_blob_get_data) blob_get_data = nullptr;
		decltype(&hb_face_count) face_count = nullptr;
		decltype(&hb_face_create) face_create = nullptr;
		decltype(&hb_face_destroy) face_destroy = nullptr;
		decltype(&hb_face_get_upem) face_get_upem = nullptr;
		decltype(&hb_face_reference_table) face_reference_table = nullptr;
		decltype(&hb_font_create) font_create = nullptr;
		decltype(&hb_font_destroy) font_destroy = nullptr;
		decltype(&hb_font_set_scale) font_set_scale = nullptr;
		decltype(&hb_font_set_var_coords_design) font_set_var_coords_design = nullptr;
		decltype(&hb_buffer_create) buffer_create = nullptr;
		decltype(&hb_buffer_destroy) buffer_destroy = nullptr;
		decltype(&hb_buffer_add_utf16) buffer_add_utf16 = nullptr;
		decltype(&hb_buffer_set_direction) buffer_set_direction = nullptr;
		decltype(&hb_buffer_set_script) buffer_set_script = nullptr;
		decltype(&hb_buffer_set_language) buffer_set_language = nullptr;
		decltype(&hb_buffer_set_cluster_level) buffer_set_cluster_level = nullptr;
		decltype(&hb_buffer_guess_segment_properties) buffer_guess_segment_properties = nullptr;
		decltype(&hb_buffer_get_length) buffer_get_length = nullptr;
		decltype(&hb_buffer_get_glyph_infos) buffer_get_glyph_infos = nullptr;
		decltype(&hb_buffer_get_glyph_positions) buffer_get_glyph_positions = nullptr;
		decltype(&hb_script_from_iso15924_tag) script_from_iso15924_tag = nullptr;
		decltype(&hb_language_from_string) language_from_string = nullptr;
		decltype(&hb_feature_from_string) feature_from_string = nullptr;
		decltype(&hb_shape) shape = nullptr;
	};

	/** Looks HarfBuzz up in what the process has loaded (InDesign's
		WRServices), or else in the library PTS_HARFBUZZ names, for tests. */
	const HarfBuzz& GetHarfBuzz()
	{
		static HarfBuzz hb;
		static std::once_flag once;
		std::call_once(once, []
		{
			void* handle = RTLD_DEFAULT;
			if (dlsym(handle, "hb_shape") == nullptr)
			{
				const char* path = std::getenv("PTS_HARFBUZZ");
				handle = path != nullptr ? dlopen(path, RTLD_LAZY | RTLD_LOCAL) : nullptr;
				if (handle == nullptr)
				{
					return;
				}
			}
			bool all = true;
			const auto find = [handle, &all](auto& function, const char* name)
			{
				function = reinterpret_cast<typename std::remove_reference<decltype(function)>::type>(dlsym(handle, name));
				all = all && function != nullptr;
			};
			find(hb.blob_create_from_file, "hb_blob_create_from_file");
			find(hb.blob_destroy, "hb_blob_destroy");
			find(hb.blob_get_data, "hb_blob_get_data");
			find(hb.face_count, "hb_face_count");
			find(hb.face_create, "hb_face_create");
			find(hb.face_destroy, "hb_face_destroy");
			find(hb.face_get_upem, "hb_face_get_upem");
			find(hb.face_reference_table, "hb_face_reference_table");
			find(hb.font_create, "hb_font_create");
			find(hb.font_destroy, "hb_font_destroy");
			find(hb.font_set_scale, "hb_font_set_scale");
			find(hb.font_set_var_coords_design, "hb_font_set_var_coords_design");
			find(hb.buffer_create, "hb_buffer_create");
			find(hb.buffer_destroy, "hb_buffer_destroy");
			find(hb.buffer_add_utf16, "hb_buffer_add_utf16");
			find(hb.buffer_set_direction, "hb_buffer_set_direction");
			find(hb.buffer_set_script, "hb_buffer_set_script");
			find(hb.buffer_set_language, "hb_buffer_set_language");
			find(hb.buffer_set_cluster_level, "hb_buffer_set_cluster_level");
			find(hb.buffer_guess_segment_properties, "hb_buffer_guess_segment_properties");
			find(hb.buffer_get_length, "hb_buffer_get_length");
			find(hb.buffer_get_glyph_infos, "hb_buffer_get_glyph_infos");
			find(hb.buffer_get_glyph_positions, "hb_buffer_get_glyph_positions");
			find(hb.script_from_iso15924_tag, "hb_script_from_iso15924_tag");
			find(hb.language_from_string, "hb_language_from_string");
			find(hb.feature_from_string, "hb_feature_from_string");
			find(hb.shape, "hb_shape");
			hb.loaded = all;
		});
		return hb;
	}

	/** A face of a font file and a font on it, kept for the process: fonts
		are few, and a face is costly to make. */
	struct Face
	{
		hb_face_t* face = nullptr;
		hb_font_t* font = nullptr;
		unsigned int upem = 1000;
	};

	uint16_t Read16(const char* data)
	{
		return static_cast<uint16_t>((static_cast<uint8_t>(data[0]) << 8) | static_cast<uint8_t>(data[1]));
	}

	/** A face's PostScript name, name ID 6, from its name table. */
	std::string PostScriptNameOf(const HarfBuzz& hb, hb_face_t* face)
	{
		hb_blob_t* blob = hb.face_reference_table(face, HB_TAG('n', 'a', 'm', 'e'));
		unsigned int length = 0;
		const char* data = hb.blob_get_data(blob, &length);
		std::string name;
		if (data != nullptr && length >= 6)
		{
			const unsigned int count = Read16(data + 2);
			const unsigned int strings = Read16(data + 4);
			for (unsigned int r = 0; r < count && 6 + 12 * (r + 1) <= length && name.empty(); r++)
			{
				const char* record = data + 6 + 12 * r;
				const uint16_t platform = Read16(record);
				const uint16_t nameID = Read16(record + 6);
				const unsigned int size = Read16(record + 8);
				const unsigned int offset = strings + Read16(record + 10);
				if (nameID != 6 || offset + size > length)
				{
					continue;
				}
				if (platform == 3 || platform == 0)
				{
					// UTF-16BE; a PostScript name is ASCII.
					for (unsigned int i = 0; i + 1 < size; i += 2)
					{
						name += static_cast<char>(Read16(data + offset + i) & 0x7f);
					}
				}
				else if (platform == 1)
				{
					name.assign(data + offset, size);
				}
			}
		}
		hb.blob_destroy(blob);
		return name;
	}

	/** The face of a file with a PostScript name, made once; null if there's none. */
	const Face* FaceOf(const HarfBuzz& hb, const std::string& path, const std::string& postScriptName)
	{
		static std::map<std::pair<std::string, std::string>, std::unique_ptr<Face>> faces;
		const auto key = std::make_pair(path, postScriptName);
		const auto found = faces.find(key);
		if (found != faces.end())
		{
			return found->second.get();
		}
		std::unique_ptr<Face> made;
		hb_blob_t* blob = hb.blob_create_from_file(path.c_str());
		const unsigned int count = hb.face_count(blob);
		for (unsigned int index = 0; index < count && made == nullptr; index++)
		{
			hb_face_t* face = hb.face_create(blob, index);
			if (count == 1 || postScriptName.empty() || PostScriptNameOf(hb, face) == postScriptName)
			{
				made.reset(new Face);
				made->face = face;
				made->font = hb.font_create(face);
				made->upem = hb.face_get_upem(face);
				if (made->upem == 0)
				{
					made->upem = 1000;
				}
			}
			else
			{
				hb.face_destroy(face);
			}
		}
		hb.blob_destroy(blob); // the face holds its own reference
		const Face* face = made.get();
		faces[key] = std::move(made);
		return face;
	}

	hb_tag_t TagOf(const std::string& script)
	{
		const std::string padded = (script + "    ").substr(0, 4);
		return HB_TAG(padded[0], padded[1], padded[2], padded[3]);
	}
}

bool PtsCanShape()
{
	return GetHarfBuzz().loaded;
}

bool PtsShape(const PtsShapeRequest& request, std::vector<PtsShapedGlyph>& out)
{
	out.clear();
	const HarfBuzz& hb = GetHarfBuzz();
	if (!hb.loaded || request.text == nullptr || request.start < 0 || request.end > static_cast<int>(request.text->size()) ||
		request.start >= request.end)
	{
		return false;
	}
	const Face* face = FaceOf(hb, request.fontPath, request.postScriptName);
	if (face == nullptr)
	{
		return false;
	}
	hb.font_set_scale(face->font, static_cast<int>(face->upem), static_cast<int>(face->upem));
	hb.font_set_var_coords_design(face->font, request.axes.empty() ? nullptr : &request.axes[0],
								  static_cast<unsigned int>(request.axes.size()));

	hb_buffer_t* buffer = hb.buffer_create();
	hb.buffer_add_utf16(buffer, reinterpret_cast<const uint16_t*>(request.text->data()), static_cast<int>(request.text->size()),
						static_cast<unsigned int>(request.start), request.end - request.start);
	hb.buffer_set_direction(buffer, request.rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
	if (!request.script.empty())
	{
		hb.buffer_set_script(buffer, hb.script_from_iso15924_tag(TagOf(request.script)));
	}
	if (!request.language.empty())
	{
		// An OpenType language tag, as HarfBuzz's private BCP 47 subtag takes it.
		std::string tag = request.language;
		while (!tag.empty() && tag.back() == ' ')
		{
			tag.pop_back();
		}
		const std::string bcp47 = "x-hbot" + tag;
		hb.buffer_set_language(buffer, hb.language_from_string(bcp47.c_str(), -1));
	}
	hb.buffer_set_cluster_level(buffer, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_CHARACTERS);
	hb.buffer_guess_segment_properties(buffer);
	std::vector<hb_feature_t> features;
	for (const std::string& string : request.features)
	{
		hb_feature_t feature;
		if (hb.feature_from_string(string.c_str(), -1, &feature))
		{
			features.push_back(feature);
		}
	}
	hb.shape(face->font, buffer, features.empty() ? nullptr : &features[0], static_cast<unsigned int>(features.size()));

	unsigned int length = 0;
	const hb_glyph_info_t* infos = hb.buffer_get_glyph_infos(buffer, &length);
	const hb_glyph_position_t* positions = hb.buffer_get_glyph_positions(buffer, &length);
	const double xScale = request.xSize / face->upem;
	const double yScale = request.ySize / face->upem;
	for (unsigned int g = 0; g < length; g++)
	{
		PtsShapedGlyph glyph;
		glyph.glyph = infos[g].codepoint;
		glyph.cluster = static_cast<int>(infos[g].cluster);
		glyph.advance = positions[g].x_advance * xScale;
		glyph.dx = positions[g].x_offset * xScale;
		glyph.dy = positions[g].y_offset * yScale;
		out.push_back(glyph);
	}
	hb.buffer_destroy(buffer);
	return true;
}

bool PtsShapeWithTatweel(const PtsShapeRequest& request, int at, PtsTatweelShape& out)
{
	out = PtsTatweelShape();
	if (request.text == nullptr || at <= request.start || at >= request.end || request.end > static_cast<int>(request.text->size()))
	{
		return false;
	}
	// Remembered by everything shaping reads, and the word.
	std::string key = request.fontPath + '\0' + request.postScriptName + '\0' + request.script + '\0' + request.language + '\0';
	for (const float axis : request.axes)
	{
		key += std::to_string(axis) + ',';
	}
	for (const std::string& feature : request.features)
	{
		key += feature + ',';
	}
	key += std::to_string(request.xSize) + ',' + std::to_string(request.ySize) + (request.rtl ? "r" : "l") + std::to_string(at - request.start) + '\0';
	for (int i = request.start; i < request.end; i++)
	{
		const char16_t unit = (*request.text)[i];
		key += static_cast<char>(unit & 0xff);
		key += static_cast<char>(unit >> 8);
	}
	static std::mutex mutex;
	static std::map<std::string, std::pair<bool, PtsTatweelShape>> shapes;
	std::lock_guard<std::mutex> lock(mutex);
	const auto found = shapes.find(key);
	if (found == shapes.end())
	{
		std::pair<bool, PtsTatweelShape> made(false, PtsTatweelShape());
		PtsTatweelShape& shape = made.second;
		// The word alone, as it is and with the tatweel; clusters as in the text.
		const std::u16string word = request.text->substr(request.start, request.end - request.start);
		const int offset = at - request.start;
		const std::u16string typed = word.substr(0, offset) + u"\u0640" + word.substr(offset);
		PtsShapeRequest plainRequest = request;
		plainRequest.text = &word;
		plainRequest.start = 0;
		plainRequest.end = static_cast<int>(word.size());
		PtsShapeRequest typedRequest = plainRequest;
		typedRequest.text = &typed;
		typedRequest.end = static_cast<int>(typed.size());
		std::vector<PtsShapedGlyph> plain;
		std::vector<PtsShapedGlyph> with;
		made.first = PtsShape(plainRequest, plain) && PtsShape(typedRequest, with);
		if (made.first)
		{
			bool seen = false;
			for (const PtsShapedGlyph& glyph : with)
			{
				if (glyph.cluster == offset)
				{
					shape.tatweel = glyph.glyph != 0 && glyph.advance > 0.0;
					seen = true;
					continue;
				}
				PtsShapedGlyph moved = glyph;
				moved.cluster = request.start + (glyph.cluster > offset ? glyph.cluster - 1 : glyph.cluster);
				if (!seen)
				{
					shape.split++;
				}
				shape.glyphs.push_back(moved);
				shape.width += glyph.advance;
			}
			shape.tatweel = shape.tatweel && seen;
			shape.same = seen && plain.size() == shape.glyphs.size();
			const double tolerance = 1e-3 * std::max(request.ySize, 1.0);
			for (size_t g = 0; g < plain.size(); g++)
			{
				shape.plainWidth += plain[g].advance;
				if (shape.same && (plain[g].glyph != shape.glyphs[g].glyph || request.start + plain[g].cluster != shape.glyphs[g].cluster ||
								   std::abs(plain[g].dy - shape.glyphs[g].dy) > tolerance))
				{
					shape.same = false;
				}
			}
		}
		if (shapes.size() > 50000)
		{
			shapes.clear(); // a bound, not a policy
		}
		shapes[key] = made;
		out = made.second;
		return made.first;
	}
	out = found->second.second;
	return found->second.first;
}

bool PtsAkiOf(const PtsShapeRequest& font, char16_t character, const PtsShapedGlyph& shaped, double& before, double& after)
{
	before = 0.0;
	after = 0.0;
	std::string key = font.fontPath + "|" + font.postScriptName + "|" + font.language + "|" + std::to_string(font.xSize) + "|" +
		std::to_string(font.ySize) + "|" + std::to_string(static_cast<int>(character));
	for (float axis : font.axes)
	{
		key += "|" + std::to_string(axis);
	}
	static std::mutex mutex;
	static std::map<std::string, std::vector<PtsShapedGlyph>> halted;
	std::vector<PtsShapedGlyph> half;
	{
		std::lock_guard<std::mutex> lock(mutex);
		const auto found = halted.find(key);
		if (found != halted.end())
		{
			half = found->second;
		}
		else
		{
			const std::u16string text(1, character);
			PtsShapeRequest request;
			request.fontPath = font.fontPath;
			request.postScriptName = font.postScriptName;
			request.axes = font.axes;
			request.xSize = font.xSize;
			request.ySize = font.ySize;
			request.language = font.language;
			request.text = &text;
			request.start = 0;
			request.end = 1;
			request.features = {"halt"};
			PtsShape(request, half);
			if (halted.size() >= 4096)
			{
				halted.clear();
			}
			halted[key] = half;
		}
	}
	if (half.size() != 1 || half[0].glyph != shaped.glyph || half[0].advance >= shaped.advance - 1e-6)
	{
		return false;
	}
	before = std::max(shaped.dx - half[0].dx, 0.0);
	after = std::max(shaped.advance - half[0].advance - before, 0.0);
	if (!(before > 1e-6 || after > 1e-6))
	{
		before = after = 0.0;
		return false;
	}
	return true;
}

std::vector<std::string> PtsFacePostScriptNames(const std::string& fontPath)
{
	std::vector<std::string> names;
	const HarfBuzz& hb = GetHarfBuzz();
	if (!hb.loaded)
	{
		return names;
	}
	hb_blob_t* blob = hb.blob_create_from_file(fontPath.c_str());
	const unsigned int count = hb.face_count(blob);
	for (unsigned int index = 0; index < count; index++)
	{
		hb_face_t* face = hb.face_create(blob, index);
		names.push_back(PostScriptNameOf(hb, face));
		hb.face_destroy(face);
	}
	hb.blob_destroy(blob);
	return names;
}

// End, PtsShaper.cpp.
