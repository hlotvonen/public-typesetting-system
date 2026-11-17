//========================================================================================
//
//  JSON: the modifier file, params and modifiers' state.
//
//========================================================================================

#include "PtsJson.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
	/** A small JSON reader: RFC 8259, enough for a settings file. */
	class Parser
	{
	public:
		explicit Parser(const std::string& text) : fText(text), fAt(0) {}

		bool ParseDocument(PtsJson& value, std::string& error)
		{
			if (!this->ParseValue(value, 0))
			{
				error = fError;
				return false;
			}
			this->SkipSpace();
			if (fAt != fText.size())
			{
				error = this->Where("text after the end");
				return false;
			}
			return true;
		}

	private:
		static const int kMaxDepth = 64;

		std::string Where(const char* what) const
		{
			int line = 1;
			for (size_t i = 0; i < fAt && i < fText.size(); i++)
			{
				if (fText[i] == '\n')
				{
					line++;
				}
			}
			return std::string(what) + " on line " + std::to_string(line);
		}

		bool Fail(const char* what)
		{
			fError = this->Where(what);
			return false;
		}

		void SkipSpace()
		{
			while (fAt < fText.size() && (fText[fAt] == ' ' || fText[fAt] == '\t' || fText[fAt] == '\n' || fText[fAt] == '\r'))
			{
				fAt++;
			}
		}

		bool Literal(const char* word)
		{
			const std::string expected(word);
			if (fText.compare(fAt, expected.size(), expected) != 0)
			{
				return this->Fail("unexpected text");
			}
			fAt += expected.size();
			return true;
		}

		bool ParseValue(PtsJson& value, int depth)
		{
			if (depth > kMaxDepth)
			{
				return this->Fail("too deeply nested");
			}
			this->SkipSpace();
			if (fAt >= fText.size())
			{
				return this->Fail("unexpected end");
			}
			const char c = fText[fAt];
			if (c == '{')
			{
				return this->ParseObject(value, depth);
			}
			if (c == '[')
			{
				return this->ParseArray(value, depth);
			}
			if (c == '"')
			{
				value.type = PtsJson::kString;
				return this->ParseString(value.string);
			}
			if (c == 't')
			{
				value.type = PtsJson::kBool;
				value.flag = true;
				return this->Literal("true");
			}
			if (c == 'f')
			{
				value.type = PtsJson::kBool;
				value.flag = false;
				return this->Literal("false");
			}
			if (c == 'n')
			{
				value.type = PtsJson::kNull;
				return this->Literal("null");
			}
			if (c == '-' || (c >= '0' && c <= '9'))
			{
				return this->ParseNumber(value);
			}
			return this->Fail("unexpected character");
		}

		bool ParseObject(PtsJson& value, int depth)
		{
			value.type = PtsJson::kObject;
			fAt++; // {
			this->SkipSpace();
			if (fAt < fText.size() && fText[fAt] == '}')
			{
				fAt++;
				return true;
			}
			for (;;)
			{
				this->SkipSpace();
				if (fAt >= fText.size() || fText[fAt] != '"')
				{
					return this->Fail("expected a name in quotes");
				}
				std::pair<std::string, PtsJson> member;
				if (!this->ParseString(member.first))
				{
					return false;
				}
				this->SkipSpace();
				if (fAt >= fText.size() || fText[fAt] != ':')
				{
					return this->Fail("expected ':'");
				}
				fAt++;
				if (!this->ParseValue(member.second, depth + 1))
				{
					return false;
				}
				value.object.push_back(member);
				this->SkipSpace();
				if (fAt < fText.size() && fText[fAt] == ',')
				{
					fAt++;
					continue;
				}
				if (fAt < fText.size() && fText[fAt] == '}')
				{
					fAt++;
					return true;
				}
				return this->Fail("expected ',' or '}'");
			}
		}

		bool ParseArray(PtsJson& value, int depth)
		{
			value.type = PtsJson::kArray;
			fAt++; // [
			this->SkipSpace();
			if (fAt < fText.size() && fText[fAt] == ']')
			{
				fAt++;
				return true;
			}
			for (;;)
			{
				PtsJson element;
				if (!this->ParseValue(element, depth + 1))
				{
					return false;
				}
				value.array.push_back(element);
				this->SkipSpace();
				if (fAt < fText.size() && fText[fAt] == ',')
				{
					fAt++;
					continue;
				}
				if (fAt < fText.size() && fText[fAt] == ']')
				{
					fAt++;
					return true;
				}
				return this->Fail("expected ',' or ']'");
			}
		}

		bool ParseHex(unsigned& code)
		{
			if (fAt + 4 > fText.size())
			{
				return this->Fail("bad \\u escape");
			}
			code = 0;
			for (int i = 0; i < 4; i++)
			{
				const char c = fText[fAt++];
				code <<= 4;
				if (c >= '0' && c <= '9') code |= c - '0';
				else if (c >= 'a' && c <= 'f') code |= c - 'a' + 10;
				else if (c >= 'A' && c <= 'F') code |= c - 'A' + 10;
				else return this->Fail("bad \\u escape");
			}
			return true;
		}

		static void AppendUTF8(std::string& out, unsigned code)
		{
			if (code < 0x80)
			{
				out += static_cast<char>(code);
			}
			else if (code < 0x800)
			{
				out += static_cast<char>(0xC0 | (code >> 6));
				out += static_cast<char>(0x80 | (code & 0x3F));
			}
			else if (code < 0x10000)
			{
				out += static_cast<char>(0xE0 | (code >> 12));
				out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (code & 0x3F));
			}
			else
			{
				out += static_cast<char>(0xF0 | (code >> 18));
				out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
				out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (code & 0x3F));
			}
		}

		bool ParseString(std::string& out)
		{
			fAt++; // "
			out.clear();
			while (fAt < fText.size())
			{
				const char c = fText[fAt++];
				if (c == '"')
				{
					return true;
				}
				if (static_cast<unsigned char>(c) < 0x20)
				{
					return this->Fail("control character in a string");
				}
				if (c != '\\')
				{
					out += c;
					continue;
				}
				if (fAt >= fText.size())
				{
					break;
				}
				const char e = fText[fAt++];
				switch (e)
				{
					case '"': out += '"'; break;
					case '\\': out += '\\'; break;
					case '/': out += '/'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					case 'n': out += '\n'; break;
					case 'r': out += '\r'; break;
					case 't': out += '\t'; break;
					case 'u':
					{
						unsigned code = 0;
						if (!this->ParseHex(code))
						{
							return false;
						}
						if (code >= 0xD800 && code < 0xDC00 && fText.compare(fAt, 2, "\\u") == 0)
						{
							fAt += 2;
							unsigned low = 0;
							if (!this->ParseHex(low))
							{
								return false;
							}
							code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
						}
						AppendUTF8(out, code);
						break;
					}
					default:
						return this->Fail("bad escape");
				}
			}
			return this->Fail("unterminated string");
		}

		bool ParseNumber(PtsJson& value)
		{
			const char* begin = fText.c_str() + fAt;
			char* end = nullptr;
			value.type = PtsJson::kNumber;
			value.number = std::strtod(begin, &end);
			if (end == begin)
			{
				return this->Fail("bad number");
			}
			fAt += end - begin;
			return true;
		}

		const std::string& fText;
		size_t fAt;
		std::string fError;
	};

	/** A value as JSON text again. */
	std::string Text(const PtsJson& value)
	{
		switch (value.type)
		{
		case PtsJson::kNull:
			return "null";
		case PtsJson::kBool:
			return value.flag ? "true" : "false";
		case PtsJson::kNumber:
		{
			if (!std::isfinite(value.number))
			{
				return "null";
			}
			char number[32];
			std::snprintf(number, sizeof(number), "%.17g", value.number);
			return number;
		}
		case PtsJson::kString:
		{
			std::string text = "\"";
			for (const char c : value.string)
			{
				if (c == '"' || c == '\\')
				{
					text += '\\';
					text += c;
				}
				else if (static_cast<unsigned char>(c) < 0x20)
				{
					char escape[8];
					std::snprintf(escape, sizeof(escape), "\\u%04x", static_cast<unsigned char>(c));
					text += escape;
				}
				else
				{
					text += c;
				}
			}
			return text + "\"";
		}
		case PtsJson::kArray:
		{
			std::string text = "[";
			for (size_t i = 0; i < value.array.size(); i++)
			{
				text += (i > 0 ? "," : "") + Text(value.array[i]);
			}
			return text + "]";
		}
		case PtsJson::kObject:
		{
			std::string text = "{";
			for (size_t i = 0; i < value.object.size(); i++)
			{
				PtsJson name;
				name.type = PtsJson::kString;
				name.string = value.object[i].first;
				text += (i > 0 ? "," : "") + Text(name) + ":" + Text(value.object[i].second);
			}
			return text + "}";
		}
		}
		return "null";
	}
}

bool PtsParseJson(const std::string& text, PtsJson& value, std::string& error)
{
	Parser parser(text);
	return parser.ParseDocument(value, error);
}

std::string PtsJsonText(const PtsJson& value)
{
	return Text(value);
}

std::string PtsMergeObjects(const std::vector<std::string>& objects)
{
	PtsJson merged;
	merged.type = PtsJson::kObject;
	for (const std::string& text : objects)
	{
		PtsJson object;
		std::string error;
		if (text.empty() || !PtsParseJson(text, object, error) || object.type != PtsJson::kObject)
		{
			continue;
		}
		for (const std::pair<std::string, PtsJson>& member : object.object)
		{
			bool replaced = false;
			for (std::pair<std::string, PtsJson>& existing : merged.object)
			{
				if (existing.first == member.first)
				{
					existing.second = member.second;
					replaced = true;
					break;
				}
			}
			if (!replaced)
			{
				merged.object.push_back(member);
			}
		}
	}
	return merged.object.empty() ? std::string() : Text(merged);
}

// End, PtsJson.cpp.
