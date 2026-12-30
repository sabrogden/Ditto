// RetentionCore.cpp: see RetentionCore.h
// Compiled without the precompiled header, it must not depend on MFC.

#include "RetentionCore.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <memory>
#include <regex>

#include "sqlite/sqlite3mc_amalgamation.h"
#include "TinyXml/tinyxml.h"

namespace Retention
{
	namespace
	{
		// the value Ditto stores for clips that are not sticky
		const double NotSticky = -2147483647.0;

		std::wstring Lower(std::wstring s)
		{
			if (!s.empty())
			{
				::CharLowerBuffW(&s[0], (DWORD)s.size());
			}
			return s;
		}

		std::wstring Trim(const std::wstring& s)
		{
			size_t a = s.find_first_not_of(L" \t\r\n");
			if (a == std::wstring::npos)
				return L"";
			size_t b = s.find_last_not_of(L" \t\r\n");
			return s.substr(a, b - a + 1);
		}

		// * matches any run of characters, ? matches one character
		bool WildcardMatch(const std::wstring& pattern, const std::wstring& text)
		{
			size_t p = 0, t = 0, star = std::wstring::npos, mark = 0;
			while (t < text.size())
			{
				if (p < pattern.size() && pattern[p] == L'*')
				{
					star = p++;
					mark = t;
				}
				else if (p < pattern.size() && (pattern[p] == L'?' || pattern[p] == text[t]))
				{
					p++;
					t++;
				}
				else if (star != std::wstring::npos)
				{
					p = star + 1;
					t = ++mark;
				}
				else
				{
					return false;
				}
			}
			while (p < pattern.size() && pattern[p] == L'*')
				p++;
			return p == pattern.size();
		}

		bool CompareValue(Compare op, Int64 value, Int64 a, Int64 b)
		{
			switch (op)
			{
			case Compare::Greater:
				return value > a;
			case Compare::Less:
				return value < a;
			default:
				return value >= (std::min)(a, b) && value <= (std::max)(a, b);
			}
		}

		Int64 AgeReference(AgeBasis basis, const ClipFacts& clip)
		{
			if (basis == AgeBasis::Copied)
				return clip.copied;
			return (std::max)(clip.used, clip.copied);
		}
	}

	Int64 UnitSeconds(TimeUnit unit)
	{
		switch (unit)
		{
		case TimeUnit::Minutes: return 60;
		case TimeUnit::Hours: return 60 * 60;
		case TimeUnit::Weeks: return 7 * 24 * 60 * 60;
		default: return 24 * 60 * 60;
		}
	}

	Int64 UnitBytes(SizeUnit unit)
	{
		return unit == SizeUnit::KB ? 1024 : 1024 * 1024;
	}

	std::string ToUtf8(const std::wstring& s)
	{
		if (s.empty())
			return "";
		int len = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), NULL, 0, NULL, NULL);
		std::string out(len, '\0');
		::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], len, NULL, NULL);
		return out;
	}

	std::wstring FromUtf8(const char* s)
	{
		if (s == NULL || *s == 0)
			return L"";
		int len = ::MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
		if (len <= 1)
			return L"";
		std::wstring out(len, L'\0');
		::MultiByteToWideChar(CP_UTF8, 0, s, -1, &out[0], len);
		out.resize(len - 1);
		return out;
	}

	bool IsValidRegex(const std::wstring& pattern)
	{
		try
		{
			std::wregex r(pattern);
			return true;
		}
		catch (const std::regex_error&)
		{
			return false;
		}
	}

	int Conditions::Count() const
	{
		return (useKind ? 1 : 0) + (useHasImage ? 1 : 0) + (useHasFiles ? 1 : 0) + (useFormat ? 1 : 0) +
			(useTextLength ? 1 : 0) + (useLines ? 1 : 0) + (useSize ? 1 : 0) + (useText ? 1 : 0) +
			(useApp ? 1 : 0) + (useAge ? 1 : 0) + (useNetwork ? 1 : 0);
	}

	bool RuleSet::HasEnabledRules() const
	{
		for (const Rule& r : rules)
		{
			if (r.enabled)
				return true;
		}
		return false;
	}

	bool RuleSet::NeedsStats() const
	{
		for (const Rule& r : rules)
		{
			if (!r.enabled)
				continue;
			const Conditions& c = r.cond;
			if (c.useKind || c.useHasImage || c.useHasFiles || c.useFormat || c.useTextLength ||
				c.useLines || c.useSize || c.useText)
				return true;
			if ((r.action == Action::KeepWithLimits && r.limits.useSize) || r.RemovesOnlyImages())
				return true;
		}
		return (defaultRule.action == Action::KeepWithLimits && defaultRule.limits.useSize) || defaultRule.RemovesOnlyImages();
	}

	Int64 RuleSet::ShortestAgeSeconds() const
	{
		Int64 shortest = 0;
		auto add = [&shortest](Int64 seconds)
		{
			if (seconds > 0 && (shortest == 0 || seconds < shortest))
				shortest = seconds;
		};

		for (const Rule& r : rules)
		{
			if (!r.enabled)
				continue;
			if (r.action == Action::KeepWithLimits && r.limits.useAge)
				add(r.limits.age * UnitSeconds(r.limits.ageUnit));
			if (r.cond.useAge && r.action != Action::KeepForever)
				add(r.cond.age * UnitSeconds(r.cond.ageUnit));
		}
		if (defaultRule.action == Action::KeepWithLimits && defaultRule.limits.useAge)
			add(defaultRule.limits.age * UnitSeconds(defaultRule.limits.ageUnit));
		return shortest;
	}

	namespace
	{
		bool CanDeleteStoredClips(const Rule& r, bool withAgeLimits)
		{
			switch (r.action)
			{
			case Action::Delete:
				return true;
			case Action::DontStore:
				return r.removeExisting;
			case Action::KeepWithLimits:
				return r.limits.useCount || r.limits.useSize || (withAgeLimits && r.limits.useAge);
			default:
				return false;
			}
		}

		bool CanDeleteStoredClips(const RuleSet& set, bool withAgeLimits)
		{
			for (const Rule& r : set.rules)
			{
				if (r.enabled && CanDeleteStoredClips(r, withAgeLimits))
					return true;
			}
			return CanDeleteStoredClips(set.defaultRule, withAgeLimits);
		}
	}

	bool RuleSet::CanDeleteClips() const
	{
		return CanDeleteStoredClips(*this, true);
	}

	bool RuleSet::NeedsCleanupAfterCopy() const
	{
		return CanDeleteStoredClips(*this, false);
	}

	bool IsStorableText(const std::wstring& text)
	{
		for (size_t i = 0; i < text.size(); i++)
		{
			unsigned int c = text[i];
			if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
			{
				i++;
				continue;
			}
			if (!(c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD)))
				return false;
		}
		return true;
	}

	RuleSet LegacyRules(bool checkMax, long maxEntries, bool checkExpire, long expireDays)
	{
		RuleSet set;
		Rule& d = set.defaultRule;
		// values the rule editor would not accept don't become a limit, "keep at most 0" least of all
		const bool countValid = maxEntries >= 1 && maxEntries <= MaxLimitValue;
		const bool ageValid = expireDays >= 1 && expireDays <= MaxAgeValue;
		d.limits.useCount = checkMax && countValid;
		if (countValid)
			d.limits.count = maxEntries;
		d.limits.useAge = checkExpire && ageValid;
		if (ageValid)
			d.limits.age = expireDays;
		d.limits.ageUnit = TimeUnit::Days;
		d.limits.ageBasis = AgeBasis::LastUsed;
		d.action = (d.limits.useCount || d.limits.useAge) ? Action::KeepWithLimits : Action::KeepForever;
		return set;
	}

	//////////////////////////////////////////////////////////////////////
	// XML

	namespace
	{
		const char* ActionNames[] = { "keepForever", "keepWithLimits", "delete", "dontStore" };
		const char* CompareNames[] = { "greater", "less", "between" };
		const char* TimeUnitNames[] = { "minutes", "hours", "days", "weeks" };
		const char* BasisNames[] = { "copied", "lastUsed" };
		const char* TextModeNames[] = { "contains", "wildcard", "regex" };
		const char* SizeUnitNames[] = { "KB", "MB" };
		const char* SizeOrderNames[] = { "oldest", "largest" };

		template <typename T, size_t N>
		bool ReadEnum(const TiXmlElement* e, const char* attr, const char* (&names)[N], T& out)
		{
			const char* v = e->Attribute(attr);
			if (v == NULL)
				return false;
			for (size_t i = 0; i < N; i++)
			{
				if (strcmp(v, names[i]) == 0)
				{
					out = (T)i;
					return true;
				}
			}
			return false;
		}

		bool ReadInt(const TiXmlElement* e, const char* attr, Int64& out)
		{
			const char* v = e->Attribute(attr);
			if (v == NULL || *v == 0)
				return false;
			char* end = NULL;
			Int64 n = _strtoi64(v, &end, 10);
			if (end == NULL || *end != 0 || n < 0 || n > 1000000000000LL)
				return false;
			out = n;
			return true;
		}

		// Only "0" and "1" are accepted, anything else would silently invert a condition.
		bool ReadBool(const TiXmlElement* e, const char* attr, bool& out)
		{
			const char* v = e->Attribute(attr);
			if (v == NULL || (strcmp(v, "0") != 0 && strcmp(v, "1") != 0))
				return false;
			out = v[0] == '1';
			return true;
		}

		// for attributes that may be left out, out keeps its value then
		bool ReadOptionalBool(const TiXmlElement* e, const char* attr, bool& out)
		{
			return e->Attribute(attr) == NULL || ReadBool(e, attr, out);
		}

		void WriteInt(TiXmlElement* e, const char* attr, Int64 value)
		{
			char buf[32];
			_i64toa_s(value, buf, sizeof(buf), 10);
			e->SetAttribute(attr, buf);
		}

		TiXmlElement* Child(TiXmlElement* parent, const char* name)
		{
			TiXmlElement* e = new TiXmlElement(name);
			parent->LinkEndChild(e);
			return e;
		}

		void WriteRule(TiXmlElement* e, const Rule& r, bool isDefault)
		{
			e->SetAttribute("action", ActionNames[(int)r.action]);
			if (r.RemovesOnlyImages())
				e->SetAttribute("imagesOnly", "1");
			if (!isDefault)
			{
				e->SetAttribute("name", ToUtf8(r.name).c_str());
				e->SetAttribute("enabled", r.enabled ? "1" : "0");
				e->SetAttribute("match", r.matchAll ? "all" : "any");
				if (r.action == Action::DontStore)
					e->SetAttribute("removeExisting", r.removeExisting ? "1" : "0");

				const Conditions& c = r.cond;
				if (c.useKind)
					WriteInt(Child(e, "Kind"), "values", c.kinds);
				if (c.useHasImage)
					Child(e, "ContainsImage")->SetAttribute("value", c.hasImage ? "1" : "0");
				if (c.useHasFiles)
					Child(e, "ContainsFiles")->SetAttribute("value", c.hasFiles ? "1" : "0");
				if (c.useFormat)
				{
					TiXmlElement* x = Child(e, "Format");
					x->SetAttribute("exact", c.formatExact ? "1" : "0");
					x->SetAttribute("value", ToUtf8(c.format).c_str());
				}
				if (c.useTextLength)
				{
					TiXmlElement* x = Child(e, "TextLength");
					x->SetAttribute("op", CompareNames[(int)c.textLengthOp]);
					WriteInt(x, "a", c.textLengthA);
					WriteInt(x, "b", c.textLengthB);
				}
				if (c.useLines)
				{
					TiXmlElement* x = Child(e, "Lines");
					x->SetAttribute("op", CompareNames[(int)c.linesOp]);
					WriteInt(x, "a", c.linesA);
					WriteInt(x, "b", c.linesB);
				}
				if (c.useSize)
				{
					TiXmlElement* x = Child(e, "Size");
					x->SetAttribute("op", CompareNames[(int)c.sizeOp]);
					WriteInt(x, "a", c.sizeA);
					WriteInt(x, "b", c.sizeB);
					x->SetAttribute("unit", SizeUnitNames[(int)c.sizeUnit]);
				}
				if (c.useText)
				{
					TiXmlElement* x = Child(e, "Text");
					x->SetAttribute("mode", TextModeNames[(int)c.textMode]);
					x->SetAttribute("caseSensitive", c.caseSensitive ? "1" : "0");
					x->SetAttribute("value", ToUtf8(c.text).c_str());
				}
				if (c.useApp)
					Child(e, "App")->SetAttribute("value", ToUtf8(c.apps).c_str());
				if (c.useAge)
				{
					TiXmlElement* x = Child(e, "Age");
					x->SetAttribute("olderThan", c.olderThan ? "1" : "0");
					WriteInt(x, "value", c.age);
					x->SetAttribute("unit", TimeUnitNames[(int)c.ageUnit]);
					x->SetAttribute("basis", BasisNames[(int)c.ageBasis]);
				}
				if (c.useNetwork)
					Child(e, "Network")->SetAttribute("value", c.fromNetwork ? "1" : "0");
			}

			if (r.action == Action::KeepWithLimits)
			{
				TiXmlElement* x = Child(e, "Limits");
				if (r.limits.useCount)
					WriteInt(x, "maxCount", r.limits.count);
				if (r.limits.useAge)
				{
					WriteInt(x, "maxAge", r.limits.age);
					x->SetAttribute("ageUnit", TimeUnitNames[(int)r.limits.ageUnit]);
					x->SetAttribute("ageBasis", BasisNames[(int)r.limits.ageBasis]);
				}
				if (r.limits.useSize)
				{
					WriteInt(x, "maxSizeMB", r.limits.sizeMB);
					if (r.limits.largestFirst)
						x->SetAttribute("sizeOrder", SizeOrderNames[1]);
				}
			}
		}

		bool IsBlank(const std::wstring& s)
		{
			return s.find_first_not_of(L" \t\r\n") == std::wstring::npos;
		}

		bool InRange(Int64 value, Int64 min, Int64 max)
		{
			return value >= min && value <= max;
		}

		// characters that are allowed in an XML 1.0 document, also as character references
		bool IsXmlChar(unsigned long long c)
		{
			return c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xD7FF) ||
				(c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
		}

		// TinyXml repairs what it doesn't understand: "R&D" is read as "RD" and "*&#0;only.exe" as "*", a
		// condition that matches far more than what was written. This accepts only the small part of XML
		// that rules are made of (elements, quoted attributes, comments, a declaration) before TinyXml
		// gets to see the text. What the elements and attributes mean is checked afterwards.
		class SyntaxCheck
		{
		public:
			SyntaxCheck(const std::string& xml, std::string& error) : m_xml(xml), m_error(error), m_pos(0) {}

			bool Run()
			{
				Skip("\xEF\xBB\xBF");
				bool markupSeen = false;
				while (m_pos < m_xml.size())
				{
					if (SkipSpace())
						continue;

					if (Skip("<!--"))
					{
						const size_t end = m_xml.find("-->", m_pos);
						if (end == std::string::npos)
							return Fail("unterminated comment");
						m_pos = end + 3;
						continue;
					}

					const bool first = !markupSeen;
					markupSeen = true;
					if (first && Skip("<?xml"))
					{
						if (!Attributes("?>", NULL))
							return false;
					}
					else if (Skip("</"))
					{
						std::string name;
						if (!Name(name))
							return Fail("malformed end tag");
						SkipSpace();
						if (!Skip(">"))
							return Fail("malformed end tag");
					}
					else if (Skip("<"))
					{
						std::string name;
						if (!Name(name))
							return Fail("unsupported markup");
						if (!Attributes(">", "/>"))
							return false;
					}
					else
					{
						return Fail("unexpected text");
					}
				}
				return true;
			}

		private:
			bool Fail(const char* what)
			{
				m_error = std::string(what) + " at position " + std::to_string(m_pos);
				return false;
			}

			bool Skip(const char* token)
			{
				const size_t length = strlen(token);
				if (m_xml.compare(m_pos, length, token) != 0)
					return false;
				m_pos += length;
				return true;
			}

			bool SkipSpace()
			{
				const size_t start = m_pos;
				while (m_pos < m_xml.size() && (m_xml[m_pos] == ' ' || m_xml[m_pos] == '\t' || m_xml[m_pos] == '\r' || m_xml[m_pos] == '\n'))
					m_pos++;
				return m_pos != start;
			}

			bool Name(std::string& out)
			{
				const size_t start = m_pos;
				while (m_pos < m_xml.size())
				{
					const char c = m_xml[m_pos];
					const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
					const bool later = m_pos > start && ((c >= '0' && c <= '9') || c == '-' || c == '.' || c == ':');
					if (!letter && !later)
						break;
					m_pos++;
				}
				out = m_xml.substr(start, m_pos - start);
				return m_pos != start;
			}

			// the attributes of a tag, up to and including one of the two ways it can end
			bool Attributes(const char* end, const char* otherEnd)
			{
				std::vector<std::string> names;
				for (;;)
				{
					const bool space = SkipSpace();
					if (Skip(end) || (otherEnd != NULL && Skip(otherEnd)))
						return true;

					std::string name;
					if (!space || !Name(name))
						return Fail("malformed tag");
					if (std::find(names.begin(), names.end(), name) != names.end())
						return Fail("duplicate attribute");
					names.push_back(name);

					SkipSpace();
					if (!Skip("="))
						return Fail("attribute without a value");
					SkipSpace();
					if (m_pos >= m_xml.size() || (m_xml[m_pos] != '"' && m_xml[m_pos] != '\''))
						return Fail("attribute value without quotes");
					if (!Value(m_xml[m_pos++]))
						return false;
				}
			}

			bool Value(char quote)
			{
				while (m_pos < m_xml.size())
				{
					const char c = m_xml[m_pos];
					if (c == quote)
					{
						m_pos++;
						return true;
					}
					if (c == '<')
						return Fail("unescaped < in an attribute value");
					if (c == '&' ? !Reference() : !Character())
						return false;
				}
				return Fail("unterminated attribute value");
			}

			bool Reference()
			{
				if (Skip("&amp;") || Skip("&lt;") || Skip("&gt;") || Skip("&quot;") || Skip("&apos;"))
					return true;
				if (!Skip("&#"))
					return Fail("invalid character reference");

				const unsigned int base = Skip("x") ? 16 : 10;
				unsigned long long value = 0;
				int digits = 0;
				while (m_pos < m_xml.size() && m_xml[m_pos] != ';')
				{
					const char c = m_xml[m_pos];
					unsigned int digit;
					if (c >= '0' && c <= '9')
						digit = c - '0';
					else if (base == 16 && c >= 'a' && c <= 'f')
						digit = c - 'a' + 10;
					else if (base == 16 && c >= 'A' && c <= 'F')
						digit = c - 'A' + 10;
					else
						return Fail("invalid character reference");

					// longer than any valid reference, and short enough that nobody who reads it overflows
					if (++digits > 8)
						return Fail("invalid character reference");
					value = value * base + digit;
					m_pos++;
				}
				if (digits == 0 || !Skip(";") || !IsXmlChar(value))
					return Fail("invalid character reference");
				return true;
			}

			// one character that is written as itself, in UTF-8
			bool Character()
			{
				const unsigned char lead = m_xml[m_pos];
				int length;
				unsigned long long value, min;
				if (lead < 0x80) { length = 1; value = lead; min = 0; }
				else if ((lead & 0xE0) == 0xC0) { length = 2; value = lead & 0x1F; min = 0x80; }
				else if ((lead & 0xF0) == 0xE0) { length = 3; value = lead & 0x0F; min = 0x800; }
				else if ((lead & 0xF8) == 0xF0) { length = 4; value = lead & 0x07; min = 0x10000; }
				else return Fail("invalid UTF-8");

				if (m_pos + length > m_xml.size())
					return Fail("invalid UTF-8");
				for (int k = 1; k < length; k++)
				{
					const unsigned char next = m_xml[m_pos + k];
					if ((next & 0xC0) != 0x80)
						return Fail("invalid UTF-8");
					value = (value << 6) | (next & 0x3F);
				}
				if (value < min || !IsXmlChar(value))
					return Fail("invalid character");
				m_pos += length;
				return true;
			}

			const std::string& m_xml;
			std::string& m_error;
			size_t m_pos;
		};

		struct ElementShape
		{
			int depth;
			const char* tag;
			const char* attributes;	// space separated, with a space at both ends
		};
		const ElementShape ElementShapes[] = {
			{ 0, "RetentionRules", " version " },
			{ 1, "Rule", " action name enabled match removeExisting imagesOnly " },
			{ 1, "Default", " action imagesOnly " },
			{ 2, "Limits", " maxCount maxAge ageUnit ageBasis maxSizeMB sizeOrder " },
			{ 2, "Kind", " values " },
			{ 2, "ContainsImage", " value " },
			{ 2, "ContainsFiles", " value " },
			{ 2, "Format", " exact value " },
			{ 2, "TextLength", " op a b " },
			{ 2, "Lines", " op a b " },
			{ 2, "Size", " op a b unit " },
			{ 2, "Text", " mode caseSensitive value " },
			{ 2, "App", " value " },
			{ 2, "Age", " olderThan value unit basis " },
			{ 2, "Network", " value " },
		};

		// The rules are read by looking up the elements and attributes that are expected. Whatever else is
		// in there would be skipped silently, and a condition that is nested one level too deep or a
		// misspelled enabled="0" would make a rule delete more. So everything else is an error.
		bool CheckStructure(const TiXmlElement* e, int depth, std::string& error)
		{
			const ElementShape* shape = NULL;
			for (const ElementShape& s : ElementShapes)
			{
				if (s.depth == depth && strcmp(s.tag, e->Value()) == 0)
					shape = &s;
			}
			if (shape == NULL)
			{
				error = std::string("unknown or misplaced element: ") + e->Value();
				return false;
			}

			for (const TiXmlAttribute* a = e->FirstAttribute(); a != NULL; a = a->Next())
			{
				if (strchr(a->Name(), ' ') != NULL || strstr(shape->attributes, (std::string(" ") + a->Name() + " ").c_str()) == NULL)
				{
					error = std::string("unknown attribute in ") + e->Value() + ": " + a->Name();
					return false;
				}
			}

			for (const TiXmlNode* child = e->FirstChild(); child != NULL; child = child->NextSibling())
			{
				if (child->ToComment() != NULL)
					continue;
				if (child->ToElement() == NULL)
				{
					error = std::string("unexpected text in ") + e->Value();
					return false;
				}
				if (!CheckStructure(child->ToElement(), depth + 1, error))
					return false;
			}
			return true;
		}

		// Parsing is strict about everything that decides what gets deleted: a value that
		// can't be understood rejects the whole rule set instead of being replaced by a default.
		bool ReadRule(const TiXmlElement* e, Rule& r, bool isDefault, std::string& error)
		{
			auto fail = [&error](const std::string& what)
			{
				error = "invalid " + what;
				return false;
			};

			if (!ReadEnum(e, "action", ActionNames, r.action))
				return fail("action");

			// for any other action this would promise to keep something that the rule doesn't keep
			if (!ReadOptionalBool(e, "imagesOnly", r.imagesOnly) || r.imagesOnly != r.RemovesOnlyImages())
				return fail("imagesOnly");

			if (isDefault)
			{
				if (r.action != Action::KeepForever && r.action != Action::KeepWithLimits)
					return fail("default action");
			}
			else
			{
				r.name = FromUtf8(e->Attribute("name"));
				if (!ReadOptionalBool(e, "enabled", r.enabled))
					return fail("enabled");
				const char* match = e->Attribute("match");
				if (match != NULL && strcmp(match, "all") != 0 && strcmp(match, "any") != 0)
					return fail("match");
				r.matchAll = match == NULL || strcmp(match, "all") == 0;
				if (!ReadOptionalBool(e, "removeExisting", r.removeExisting))
					return fail("removeExisting");
			}

			std::vector<std::string> seen;
			for (const TiXmlElement* x = e->FirstChildElement(); x != NULL; x = x->NextSiblingElement())
			{
				const std::string tag = x->Value();
				Conditions& c = r.cond;

				if (std::find(seen.begin(), seen.end(), tag) != seen.end())
					return fail("duplicate element: " + tag);
				seen.push_back(tag);

				if (tag == "Limits")
				{
					if (r.action != Action::KeepWithLimits)
						return fail("Limits for this action");

					Limits& l = r.limits;
					if (x->Attribute("maxCount"))
					{
						if (!ReadInt(x, "maxCount", l.count) || !InRange(l.count, 1, MaxLimitValue))
							return fail("maxCount");
						l.useCount = true;
					}
					if (x->Attribute("maxAge"))
					{
						if (!ReadInt(x, "maxAge", l.age) || !InRange(l.age, 1, MaxAgeValue) ||
							!ReadEnum(x, "ageUnit", TimeUnitNames, l.ageUnit) ||
							!ReadEnum(x, "ageBasis", BasisNames, l.ageBasis))
							return fail("maxAge");
						l.useAge = true;
					}
					if (x->Attribute("maxSizeMB"))
					{
						if (!ReadInt(x, "maxSizeMB", l.sizeMB) || !InRange(l.sizeMB, 1, MaxLimitValue))
							return fail("maxSizeMB");
						l.useSize = true;
					}
					if (x->Attribute("sizeOrder"))
					{
						if (!l.useSize || !ReadEnum(x, "sizeOrder", SizeOrderNames, l.largestFirst))
							return fail("sizeOrder");
					}
				}
				else if (isDefault)
				{
					return fail("element in default rule: " + tag);
				}
				else if (tag == "Kind")
				{
					Int64 v = 0;
					if (!ReadInt(x, "values", v) || v <= 0 || v > 31)
						return fail("Kind");
					c.kinds = (int)v;
					c.useKind = true;
				}
				else if (tag == "ContainsImage")
				{
					if (!ReadBool(x, "value", c.hasImage))
						return fail("ContainsImage");
					c.useHasImage = true;
				}
				else if (tag == "ContainsFiles")
				{
					if (!ReadBool(x, "value", c.hasFiles))
						return fail("ContainsFiles");
					c.useHasFiles = true;
				}
				else if (tag == "Format")
				{
					c.format = FromUtf8(x->Attribute("value"));
					if (!ReadBool(x, "exact", c.formatExact) || IsBlank(c.format))
						return fail("Format");
					c.useFormat = true;
				}
				else if (tag == "TextLength")
				{
					if (!ReadEnum(x, "op", CompareNames, c.textLengthOp) || !ReadInt(x, "a", c.textLengthA) || !ReadInt(x, "b", c.textLengthB) ||
						!InRange(c.textLengthA, 0, MaxConditionValue) || !InRange(c.textLengthB, 0, MaxConditionValue))
						return fail("TextLength");
					c.useTextLength = true;
				}
				else if (tag == "Lines")
				{
					if (!ReadEnum(x, "op", CompareNames, c.linesOp) || !ReadInt(x, "a", c.linesA) || !ReadInt(x, "b", c.linesB) ||
						!InRange(c.linesA, 0, MaxConditionValue) || !InRange(c.linesB, 0, MaxConditionValue))
						return fail("Lines");
					c.useLines = true;
				}
				else if (tag == "Size")
				{
					if (!ReadEnum(x, "op", CompareNames, c.sizeOp) || !ReadInt(x, "a", c.sizeA) || !ReadInt(x, "b", c.sizeB) ||
						!ReadEnum(x, "unit", SizeUnitNames, c.sizeUnit) ||
						!InRange(c.sizeA, 1, MaxConditionValue) || !InRange(c.sizeB, c.sizeOp == Compare::Between ? 1 : 0, MaxConditionValue))
						return fail("Size");
					c.useSize = true;
				}
				else if (tag == "Text")
				{
					c.text = FromUtf8(x->Attribute("value"));
					if (!ReadBool(x, "caseSensitive", c.caseSensitive) || !ReadEnum(x, "mode", TextModeNames, c.textMode) || c.text.empty())
						return fail("Text");
					if (c.textMode == TextMode::Regex && !IsValidRegex(c.text))
						return fail("regular expression");
					c.useText = true;
				}
				else if (tag == "App")
				{
					c.apps = FromUtf8(x->Attribute("value"));
					if (IsBlank(c.apps))
						return fail("App");
					c.useApp = true;
				}
				else if (tag == "Age")
				{
					if (!ReadBool(x, "olderThan", c.olderThan) || !ReadInt(x, "value", c.age) || !InRange(c.age, 1, MaxAgeValue) ||
						!ReadEnum(x, "unit", TimeUnitNames, c.ageUnit) || !ReadEnum(x, "basis", BasisNames, c.ageBasis))
						return fail("Age");
					c.useAge = true;
				}
				else if (tag == "Network")
				{
					if (!ReadBool(x, "value", c.fromNetwork))
						return fail("Network");
					c.useNetwork = true;
				}
				else
				{
					// dropping an unknown condition would make the rule match more clips than intended
					return fail("unknown element: " + tag);
				}
			}

			if (r.action == Action::KeepWithLimits && !r.limits.useCount && !r.limits.useAge && !r.limits.useSize)
				return fail("Limits");

			if (!isDefault)
			{
				const Conditions& c = r.cond;
				if (c.Count() == 0)
					return fail("rule without conditions");
				if (r.action == Action::DontStore && !r.removeExisting && c.useAge && (r.matchAll || c.Count() == 1))
					return fail("\"Don't store\" rule that can never apply");
			}

			return true;
		}
	}

	namespace
	{
		// TinyXml's own printer leaves text like "&#x41;" unescaped and writes non ASCII
		// characters raw. A pattern that comes back different can match completely different
		// clips, so everything outside of printable ASCII is written as a character reference;
		// that also survives ini files that are stored in the ANSI code page.
		void AppendEscaped(const char* utf8, std::string& out)
		{
			const std::wstring text = FromUtf8(utf8);
			for (size_t i = 0; i < text.size(); i++)
			{
				unsigned int c = text[i];
				if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
				{
					c = 0x10000 + ((c - 0xD800) << 10) + (text[i + 1] - 0xDC00);
					i++;
				}

				if (c < 0x20 || c > 0x7E || c == '&' || c == '<' || c == '>' || c == '"' || c == '\'')
				{
					char ref[16];
					sprintf_s(ref, "&#x%X;", c);
					out += ref;
				}
				else
				{
					out += (char)c;
				}
			}
		}

		void AppendElement(const TiXmlElement* e, std::string& out)
		{
			out += '<';
			out += e->Value();
			for (const TiXmlAttribute* a = e->FirstAttribute(); a != NULL; a = a->Next())
			{
				out += ' ';
				out += a->Name();
				out += "=\"";
				AppendEscaped(a->Value(), out);
				out += '"';
			}

			const TiXmlElement* child = e->FirstChildElement();
			if (child == NULL)
			{
				out += " />";
				return;
			}

			out += '>';
			for (; child != NULL; child = child->NextSiblingElement())
				AppendElement(child, out);
			out += "</";
			out += e->Value();
			out += '>';
		}
	}

	std::string SerializeRules(const RuleSet& set)
	{
		TiXmlDocument doc;
		TiXmlElement* root = new TiXmlElement("RetentionRules");
		doc.LinkEndChild(root);
		root->SetAttribute("version", "1");

		for (const Rule& r : set.rules)
			WriteRule(Child(root, "Rule"), r, false);
		WriteRule(Child(root, "Default"), set.defaultRule, true);

		// the result is stored in an ini file or the registry: one line, ASCII only
		std::string out;
		AppendElement(root, out);
		return out;
	}

	bool ParseRules(const std::string& utf8Xml, RuleSet& out, std::string& error)
	{
		if (utf8Xml.find('\0') != std::string::npos)
		{
			error = "unexpected null character";
			return false;
		}

		if (!SyntaxCheck(utf8Xml, error).Run())
			return false;

		TiXmlDocument doc;
		const char* rest = doc.Parse(utf8Xml.c_str(), 0, TIXML_ENCODING_UTF8);
		if (doc.Error())
		{
			error = doc.ErrorDesc();
			return false;
		}
		// TinyXml stops without an error at anything that doesn't start like markup
		if (rest != NULL && *rest != 0)
		{
			error = "unexpected content after the rules";
			return false;
		}

		const TiXmlElement* root = NULL;
		for (const TiXmlNode* node = doc.FirstChild(); node != NULL; node = node->NextSibling())
		{
			if (node->ToComment() != NULL || node->ToDeclaration() != NULL)
				continue;
			if (node->ToElement() == NULL || root != NULL)
			{
				error = "there must be exactly one RetentionRules element";
				return false;
			}
			root = node->ToElement();
		}
		if (root == NULL || strcmp(root->Value(), "RetentionRules") != 0)
		{
			error = "missing RetentionRules element";
			return false;
		}
		if (!CheckStructure(root, 0, error))
			return false;
		const char* version = root->Attribute("version");
		if (version == NULL || strcmp(version, "1") != 0)
		{
			error = "unsupported version";
			return false;
		}

		RuleSet set;
		bool hasDefault = false;
		for (const TiXmlElement* e = root->FirstChildElement(); e != NULL; e = e->NextSiblingElement())
		{
			const std::string tag = e->Value();
			if (tag == "Rule")
			{
				Rule r;
				if (!ReadRule(e, r, false, error))
					return false;
				set.rules.push_back(r);
			}
			else if (tag == "Default")
			{
				if (hasDefault || !ReadRule(e, set.defaultRule, true, error))
				{
					if (error.empty())
						error = "more than one Default";
					return false;
				}
				hasDefault = true;
			}
			else
			{
				error = "unknown element: " + tag;
				return false;
			}
		}

		if (!hasDefault)
		{
			error = "missing Default element";
			return false;
		}

		out = set;
		return true;
	}

	//////////////////////////////////////////////////////////////////////
	// Facts

	bool IsImageFormat(const std::wstring& name)
	{
		const std::wstring lower = Lower(name);
		return lower == L"cf_dib" || lower == L"cf_dibv5" || lower == L"png" || lower == L"cf_bitmap";
	}

	void ClassifyFormats(const std::vector<std::wstring>& names, ClipFacts& facts)
	{
		bool plain = false, rich = false, image = false, files = false, notImage = false;
		facts.formats.clear();

		for (const std::wstring& original : names)
		{
			if (!facts.formats.empty())
				facts.formats += L'\n';
			facts.formats += original;

			if (IsImageFormat(original))
			{
				image = true;
				continue;
			}
			notImage = true;

			const std::wstring name = Lower(original);
			if (name == L"cf_unicodetext" || name == L"cf_text")
				plain = true;
			else if (name == L"rich text format" || name == L"html format")
				rich = true;
			else if (name == L"cf_hdrop")
				files = true;
		}

		facts.hasText = plain;
		facts.hasImage = image;
		facts.hasFiles = files;
		facts.onlyImage = image && !notImage;

		if (files)
			facts.kind = KindFiles;
		else if (plain)
			facts.kind = rich ? KindRichText : KindText;
		else if (image)
			facts.kind = KindImage;
		else if (rich)
			facts.kind = KindRichText;
		else
			facts.kind = KindOther;
	}

	void MeasureText(const wchar_t* text, size_t maxChars, ClipFacts& facts)
	{
		facts.textLength = 0;
		facts.lines = 0;
		if (text == NULL)
			return;

		for (size_t i = 0; i < maxChars && text[i] != 0; i++)
		{
			// count a surrogate pair as one character
			if (text[i] < 0xDC00 || text[i] > 0xDFFF)
				facts.textLength++;
			if (text[i] == L'\n')
				facts.lines++;
		}
		if (facts.textLength > 0)
			facts.lines++;
	}

	void MeasureAnsiText(const char* text, size_t maxChars, ClipFacts& facts)
	{
		facts.textLength = 0;
		facts.lines = 0;
		if (text == NULL)
			return;

		for (size_t i = 0; i < maxChars && text[i] != 0; i++)
		{
			facts.textLength++;
			if (text[i] == '\n')
				facts.lines++;
		}
		if (facts.textLength > 0)
			facts.lines++;
	}

	//////////////////////////////////////////////////////////////////////
	// Matching

	namespace
	{
		Match FromBool(bool b)
		{
			return b ? Match::Yes : Match::No;
		}

		// compiling a pattern is much more expensive than running it, and the same few
		// patterns are used for every clip
		const std::wregex& CompiledRegex(const Conditions& c)
		{
			thread_local std::map<std::pair<std::wstring, bool>, std::wregex> cache;
			const auto key = std::make_pair(c.text, c.caseSensitive);
			auto it = cache.find(key);
			if (it != cache.end())
				return it->second;

			std::regex_constants::syntax_option_type flags = std::regex_constants::ECMAScript;
			if (!c.caseSensitive)
				flags |= std::regex_constants::icase;
			std::wregex compiled(c.text, flags);

			if (cache.size() >= 128)
				cache.clear();
			return cache.emplace(key, std::move(compiled)).first->second;
		}

		Match MatchText(const Conditions& c, const ClipFacts& clip, const TextLoader& loadText)
		{
			if (!clip.hasText)
				return Match::No;

			std::wstring text;
			if (!loadText || !loadText(clip, text))
				return Match::Error;

			// The whole text is searched: a prefix can miss a match and "$" would match where it was cut.
			// Patterns that are too expensive for a text make std::regex throw, which is an Error.
			if (c.textMode == TextMode::Regex)
			{
				try
				{
					return FromBool(std::regex_search(text, CompiledRegex(c)));
				}
				catch (const std::regex_error&)
				{
					return Match::Error;
				}
			}

			std::wstring pattern = c.text;
			if (!c.caseSensitive)
			{
				text = Lower(text);
				pattern = Lower(pattern);
			}

			if (c.textMode == TextMode::Wildcard)
				return FromBool(WildcardMatch(pattern, text));
			return FromBool(text.find(pattern) != std::wstring::npos);
		}

		bool MatchFormat(const Conditions& c, const ClipFacts& clip)
		{
			const std::wstring wanted = Lower(c.format);
			const std::wstring all = Lower(clip.formats);
			size_t start = 0;
			while (start <= all.size())
			{
				size_t end = all.find(L'\n', start);
				if (end == std::wstring::npos)
					end = all.size();
				const std::wstring name = all.substr(start, end - start);
				if (c.formatExact ? name == wanted : name.find(wanted) != std::wstring::npos)
					return true;
				start = end + 1;
			}
			return false;
		}

		bool MatchApp(const Conditions& c, const ClipFacts& clip)
		{
			if (clip.app.empty())
				return false;

			const std::wstring app = Lower(clip.app);
			const std::wstring list = Lower(c.apps);
			size_t start = 0;
			while (start <= list.size())
			{
				size_t end = list.find(L';', start);
				if (end == std::wstring::npos)
					end = list.size();
				const std::wstring pattern = Trim(list.substr(start, end - start));
				if (!pattern.empty() && WildcardMatch(pattern, app))
					return true;
				start = end + 1;
			}
			return false;
		}
	}

	Match MatchRule(const Rule& rule, const ClipFacts& clip, Int64 now, const TextLoader& loadText, bool capture)
	{
		const Conditions& c = rule.cond;

		// a rule without conditions matches nothing, never everything
		if (c.Count() == 0)
			return Match::No;

		// a new copy has no age yet, so an age condition is false for it
		if (capture && c.useAge && (rule.matchAll || c.Count() == 1))
			return Match::No;

		const bool all = rule.matchAll;
		bool decided = false;
		Match result = Match::No;

		auto add = [&](Match m)
		{
			if (all && m == Match::No)
			{
				result = Match::No;
				decided = true;
			}
			else if (!all && m == Match::Yes)
			{
				result = Match::Yes;
				decided = true;
			}
			return decided;
		};

		bool error = false;

		// cheap conditions first
		if (c.useKind && add(FromBool((c.kinds & clip.kind) != 0))) return result;
		if (c.useHasImage && add(FromBool(clip.hasImage == c.hasImage))) return result;
		if (c.useHasFiles && add(FromBool(clip.hasFiles == c.hasFiles))) return result;
		if (c.useNetwork && add(FromBool(clip.originKnown && clip.fromNetwork == c.fromNetwork))) return result;
		if (c.useTextLength && add(FromBool(clip.hasText && CompareValue(c.textLengthOp, clip.textLength, c.textLengthA, c.textLengthB)))) return result;
		if (c.useLines && add(FromBool(clip.hasText && CompareValue(c.linesOp, clip.lines, c.linesA, c.linesB)))) return result;
		if (c.useSize)
		{
			const Int64 unit = UnitBytes(c.sizeUnit);
			if (add(FromBool(CompareValue(c.sizeOp, clip.size, c.sizeA * unit, c.sizeB * unit)))) return result;
		}
		if (c.useAge && !capture)
		{
			const Int64 age = now - AgeReference(c.ageBasis, clip);
			const Int64 limit = c.age * UnitSeconds(c.ageUnit);
			if (add(FromBool(c.olderThan ? age > limit : age < limit))) return result;
		}
		if (c.useApp && add(FromBool(MatchApp(c, clip)))) return result;
		if (c.useFormat && add(FromBool(MatchFormat(c, clip)))) return result;
		if (c.useText)
		{
			Match m = MatchText(c, clip, loadText);
			if (m == Match::Error)
				error = true;
			else if (add(m))
				return result;
		}

		if (error)
			return Match::Error;
		return all ? Match::Yes : Match::No;
	}

	int FirstCaptureMatch(const RuleSet& set, const ClipFacts& clip, const TextLoader& loadText)
	{
		for (size_t i = 0; i < set.rules.size(); i++)
		{
			const Rule& r = set.rules[i];
			if (!r.enabled)
				continue;
			Match m = MatchRule(r, clip, 0, loadText, true);
			if (m == Match::Yes || (m == Match::Error && r.action == Action::DontStore))
				return (int)i;
		}
		return -1;
	}

	Int64 EarlyDropSize(const RuleSet& set)
	{
		for (const Rule& r : set.rules)
		{
			if (!r.enabled)
				continue;
			if (r.action == Action::DontStore && r.cond.Count() == 1 && r.cond.useSize && r.cond.sizeOp == Compare::Greater)
				return r.cond.sizeA * UnitBytes(r.cond.sizeUnit);
			return 0;
		}
		return 0;
	}

	//////////////////////////////////////////////////////////////////////
	// Planning

	namespace
	{
		// what a clip adds to the total size limit of a rule
		Int64 LimitedSize(const Rule& rule, const ClipFacts& clip)
		{
			return rule.RemovesOnlyImages() ? clip.imageSize : clip.size;
		}
	}

	Plan ComputePlan(const RuleSet& set, const std::vector<ClipFacts>& facts, Int64 now, const TextLoader& loadText,
		bool withShadowing, const std::atomic<bool>* cancel)
	{
		Plan plan;
		const int defaultIndex = (int)set.rules.size();
		const bool needsStats = set.NeedsStats();
		plan.decisions.resize(facts.size());
		plan.perRule.resize(set.rules.size() + 1);

		struct Usage
		{
			Int64 count = 0;
			Int64 bytes = 0;
			std::vector<size_t> bySize;		// clips to choose from if the largest ones go first
		};
		std::vector<Usage> usage(set.rules.size() + 1);

		for (size_t i = 0; i < facts.size(); i++)
		{
			if (cancel != nullptr && cancel->load())
			{
				plan.cancelled = true;
				return plan;
			}

			const ClipFacts& clip = facts[i];
			Decision& d = plan.decisions[i];
			d.clip = (int)i;
			plan.totalBytes += clip.size;

			if (clip.protection != Protection::None)
			{
				d.verdict = Verdict::Protected;
				switch (clip.protection)
				{
				case Protection::Group: d.reason = Reason::ProtectedGroup; break;
				case Protection::Shortcut: d.reason = Reason::ProtectedShortcut; break;
				case Protection::Sticky: d.reason = Reason::ProtectedSticky; break;
				case Protection::CopyBuffer: d.reason = Reason::ProtectedCopyBuffer; break;
				default: d.reason = Reason::ProtectedNever; break;
				}
				plan.protectedCount++;
				continue;
			}

			if (needsStats && !clip.statsValid)
			{
				d.verdict = Verdict::Unknown;
				d.reason = Reason::NoData;
				continue;
			}

			// the text is read at most once per clip, however many rules look at it
			bool textTried = false, textOk = false;
			std::wstring text;
			TextLoader cached = [&](const ClipFacts& c, std::wstring& out)
			{
				if (!textTried)
				{
					textTried = true;
					textOk = loadText && loadText(c, text);
				}
				out = text;
				return textOk;
			};

			int assigned = defaultIndex;
			bool failed = false;
			for (int r = 0; r < defaultIndex; r++)
			{
				const Rule& rule = set.rules[r];
				if (!rule.enabled)
					continue;
				Match m = MatchRule(rule, clip, now, cached, false);
				if (m == Match::Error)
				{
					d.verdict = Verdict::Unknown;
					d.reason = Reason::NotEvaluated;
					d.value = r;
					failed = true;
					break;
				}
				if (m == Match::Yes)
				{
					assigned = r;
					break;
				}
			}
			if (failed)
				continue;

			if (withShadowing)
			{
				for (int r = assigned + 1; r < defaultIndex; r++)
				{
					const Rule& rule = set.rules[r];
					if (rule.enabled && MatchRule(rule, clip, now, cached, false) == Match::Yes)
					{
						RuleStats& s = plan.perRule[r];
						s.shadowed++;
						if (s.firstShadowingRule < 0)
							s.firstShadowingRule = assigned;
					}
				}
			}

			d.rule = assigned;
			RuleStats& stats = plan.perRule[assigned];
			stats.matches++;

			const Rule& rule = assigned == defaultIndex ? set.defaultRule : set.rules[assigned];
			if (rule.RemovesOnlyImages() && !clip.hasImage)
			{
				// not counted for the limits either, they are about images
				d.verdict = Verdict::Keep;
				d.reason = Reason::NoImage;
				continue;
			}

			switch (rule.action)
			{
			case Action::KeepForever:
				d.verdict = Verdict::Keep;
				d.reason = Reason::KeepForever;
				break;
			case Action::Delete:
				d.verdict = Verdict::Delete;
				d.reason = Reason::DeleteRule;
				break;
			case Action::DontStore:
				d.verdict = rule.removeExisting ? Verdict::Delete : Verdict::BlocksNewOnly;
				d.reason = rule.removeExisting ? Reason::RemoveExisting : Reason::BlocksNewOnly;
				break;
			case Action::KeepWithLimits:
			{
				const Limits& l = rule.limits;
				Usage& u = usage[assigned];
				d.verdict = Verdict::Keep;
				d.reason = (l.useCount || l.useAge || l.useSize) ? Reason::WithinLimits : Reason::NoLimits;

				const Int64 age = now - AgeReference(l.ageBasis, clip);
				const Int64 maxAge = l.age * UnitSeconds(l.ageUnit);
				const Int64 maxBytes = l.sizeMB * 1024 * 1024;
				const Int64 bytes = LimitedSize(rule, clip);
				if (l.useAge && age > maxAge)
				{
					d.verdict = Verdict::Delete;
					d.reason = Reason::AgeLimit;
					d.value = age;
					d.limit = maxAge;
				}
				else if (l.useCount && u.count >= l.count)
				{
					d.verdict = Verdict::Delete;
					d.reason = Reason::CountLimit;
					d.value = u.count + 1;
					d.limit = l.count;
				}
				else if (l.useSize && !l.largestFirst && u.bytes + bytes > maxBytes)
				{
					d.verdict = Verdict::Delete;
					d.reason = Reason::SizeLimit;
					d.value = u.bytes + bytes;
					d.limit = maxBytes;
				}
				else
				{
					u.count++;
					u.bytes += bytes;
					if (l.useSize && l.largestFirst)
						u.bySize.push_back(i);
				}
				break;
			}
			}
		}

		// The largest clips can only be chosen once all clips of a rule are known
		for (int r = 0; r <= defaultIndex; r++)
		{
			const Rule& rule = r == defaultIndex ? set.defaultRule : set.rules[r];
			Usage& u = usage[r];
			const Int64 maxBytes = rule.limits.sizeMB * 1024 * 1024;
			if (u.bySize.empty() || u.bytes <= maxBytes)
				continue;

			// The newest clip goes last, whatever its size. Otherwise a large image could be gone from the
			// history seconds after it was copied. Of clips with the same size the one unused for longest goes first
			std::sort(u.bySize.begin() + 1, u.bySize.end(), [&](size_t a, size_t b)
			{
				const Int64 sizeA = LimitedSize(rule, facts[a]), sizeB = LimitedSize(rule, facts[b]);
				if (sizeA != sizeB)
					return sizeA > sizeB;
				const Int64 usedA = AgeReference(AgeBasis::LastUsed, facts[a]), usedB = AgeReference(AgeBasis::LastUsed, facts[b]);
				return usedA != usedB ? usedA < usedB : a > b;
			});
			std::rotate(u.bySize.begin(), u.bySize.begin() + 1, u.bySize.end());

			for (size_t i : u.bySize)
			{
				if (u.bytes <= maxBytes)
					break;
				Decision& d = plan.decisions[i];
				d.verdict = Verdict::Delete;
				d.reason = Reason::LargestFirst;
				d.value = u.bytes;
				d.limit = maxBytes;
				u.bytes -= LimitedSize(rule, facts[i]);
			}
		}

		for (size_t i = 0; i < facts.size(); i++)
		{
			Decision& d = plan.decisions[i];
			if (d.verdict != Verdict::Delete)
				continue;

			const Rule& rule = d.rule == defaultIndex ? set.defaultRule : set.rules[d.rule];
			RuleStats& stats = plan.perRule[d.rule];
			if (rule.RemovesOnlyImages() && !facts[i].onlyImage)
			{
				d.verdict = Verdict::RemoveImages;
				stats.imageRemovals++;
				plan.imageRemovalCount++;
				plan.imageRemovalBytes += facts[i].imageSize;
			}
			else
			{
				stats.deletes++;
				plan.deleteCount++;
				plan.deleteBytes += facts[i].size;
			}
		}

		return plan;
	}

	//////////////////////////////////////////////////////////////////////
	// Database

	namespace
	{
		struct Statement
		{
			sqlite3_stmt* s = NULL;
			~Statement() { sqlite3_finalize(s); }
			bool Prepare(sqlite3* db, const char* sql, std::string& error)
			{
				if (sqlite3_prepare_v2(db, sql, -1, &s, NULL) != SQLITE_OK)
				{
					error = sqlite3_errmsg(db);
					return false;
				}
				return true;
			}
		};

		bool Exec(sqlite3* db, const char* sql, std::string& error)
		{
			char* msg = NULL;
			if (sqlite3_exec(db, sql, NULL, NULL, &msg) != SQLITE_OK)
			{
				error = msg != NULL ? msg : sqlite3_errmsg(db);
				sqlite3_free(msg);
				return false;
			}
			return true;
		}

		bool ColumnExists(sqlite3* db, const char* column)
		{
			Statement st;
			std::string ignored;
			std::string sql = std::string("SELECT ") + column + " FROM Main LIMIT 0";
			return st.Prepare(db, sql.c_str(), ignored);
		}

		std::wstring ColumnText(sqlite3_stmt* s, int i)
		{
			return FromUtf8((const char*)sqlite3_column_text(s, i));
		}
	}

	bool EnsureSchema(sqlite3* db, std::string& error)
	{
		if (!ColumnExists(db, "sourceApp") && !Exec(db, "ALTER TABLE Main ADD sourceApp TEXT", error))
			return false;
		if (!ColumnExists(db, "fromNetwork") && !Exec(db, "ALTER TABLE Main ADD fromNetwork INTEGER", error))
			return false;
		if (!ColumnExists(db, "lastCopyDate") && !Exec(db, "ALTER TABLE Main ADD lastCopyDate INTEGER", error))
			return false;

		// Cached facts about the data of a clip, the triggers drop a row as soon as the data changes.
		return Exec(db,
			"CREATE TABLE IF NOT EXISTS ClipStats("
			"clipID INTEGER PRIMARY KEY, kind INTEGER, flags INTEGER, textLength INTEGER, lineCount INTEGER, dataSize INTEGER, imageSize INTEGER, formats TEXT);"
			"CREATE TRIGGER IF NOT EXISTS ClipStats_data_insert AFTER INSERT ON Data FOR EACH ROW "
			"BEGIN DELETE FROM ClipStats WHERE clipID = new.lParentID; END;"
			"CREATE TRIGGER IF NOT EXISTS ClipStats_data_update AFTER UPDATE ON Data FOR EACH ROW "
			"BEGIN DELETE FROM ClipStats WHERE clipID = old.lParentID OR clipID = new.lParentID; END;"
			"CREATE TRIGGER IF NOT EXISTS ClipStats_data_delete AFTER DELETE ON Data FOR EACH ROW "
			"BEGIN DELETE FROM ClipStats WHERE clipID = old.lParentID; END;"
			"CREATE TRIGGER IF NOT EXISTS ClipStats_main_delete AFTER DELETE ON Main FOR EACH ROW "
			"BEGIN DELETE FROM ClipStats WHERE clipID = old.lID; END;",
			error);
	}

	bool RefreshStats(sqlite3* db, std::string& error, const std::atomic<bool>* cancel)
	{
		std::vector<int> missing;
		{
			Statement st;
			if (!st.Prepare(db, "SELECT lID FROM Main WHERE bIsGroup = 0 AND lID NOT IN (SELECT clipID FROM ClipStats)", error))
				return false;
			int rc;
			while ((rc = sqlite3_step(st.s)) == SQLITE_ROW)
				missing.push_back(sqlite3_column_int(st.s, 0));
			if (rc != SQLITE_DONE)
			{
				error = sqlite3_errmsg(db);
				return false;
			}
		}

		const size_t batchSize = 200;
		for (size_t start = 0; start < missing.size(); start += batchSize)
		{
			if (cancel != nullptr && cancel->load())
				return true;

			// one short write transaction per batch so saving new copies is not blocked for long
			if (!Exec(db, "BEGIN IMMEDIATE", error))
				return false;

			bool ok = true;
			{
				Statement formats, text, insert;
				ok = formats.Prepare(db, "SELECT strClipBoardFormat, length(ooData), lID FROM Data WHERE lParentID = ?", error) &&
					text.Prepare(db, "SELECT ooData FROM Data WHERE lID = ?", error) &&
					insert.Prepare(db, "INSERT OR REPLACE INTO ClipStats VALUES(?,?,?,?,?,?,?,?)", error);

				const size_t end = (std::min)(start + batchSize, missing.size());
				for (size_t i = start; ok && i < end; i++)
				{
					ClipFacts f;
					std::vector<std::wstring> names;
					Int64 unicodeRow = -1, ansiRow = -1;

					sqlite3_reset(formats.s);
					sqlite3_bind_int(formats.s, 1, missing[i]);
					int rc;
					while ((rc = sqlite3_step(formats.s)) == SQLITE_ROW)
					{
						std::wstring name = ColumnText(formats.s, 0);
						const Int64 bytes = sqlite3_column_int64(formats.s, 1);
						f.size += bytes;
						if (IsImageFormat(name))
							f.imageSize += bytes;
						const std::wstring lower = Lower(name);
						if (lower == L"cf_unicodetext")
							unicodeRow = sqlite3_column_int64(formats.s, 2);
						else if (lower == L"cf_text")
							ansiRow = sqlite3_column_int64(formats.s, 2);
						names.push_back(std::move(name));
					}
					if (rc != SQLITE_DONE)
					{
						error = sqlite3_errmsg(db);
						ok = false;
						break;
					}
					sqlite3_reset(formats.s);

					// no data rows: either still being saved or broken, don't cache anything
					if (names.empty())
						continue;

					ClassifyFormats(names, f);

					const Int64 textRow = unicodeRow >= 0 ? unicodeRow : ansiRow;
					if (textRow >= 0)
					{
						sqlite3_reset(text.s);
						sqlite3_bind_int64(text.s, 1, textRow);
						const int textResult = sqlite3_step(text.s);
						if (textResult == SQLITE_INTERRUPT)
						{
							error = sqlite3_errmsg(db);
							ok = false;
							break;
						}

						bool readable = textResult == SQLITE_ROW && sqlite3_column_type(text.s, 0) != SQLITE_NULL;
						if (readable)
						{
							const void* blob = sqlite3_column_blob(text.s, 0);
							const int bytes = sqlite3_column_bytes(text.s, 0);
							if (blob == NULL && (bytes > 0 || sqlite3_errcode(db) == SQLITE_NOMEM))
								readable = false;
							else if (unicodeRow >= 0)
								MeasureText((const wchar_t*)blob, bytes / sizeof(wchar_t), f);
							else
								MeasureAnsiText((const char*)blob, bytes, f);
						}
						sqlite3_reset(text.s);

						// a length of 0 would be indistinguishable from an empty text and could get the clip
						// deleted. Without statistics the clip is kept and measured again the next time
						if (!readable)
							continue;
					}

					const int flags = (f.hasText ? 1 : 0) | (f.hasImage ? 2 : 0) | (f.hasFiles ? 4 : 0) | (f.onlyImage ? 8 : 0);
					const std::string joined = ToUtf8(f.formats);
					sqlite3_reset(insert.s);
					sqlite3_bind_int(insert.s, 1, missing[i]);
					sqlite3_bind_int(insert.s, 2, f.kind);
					sqlite3_bind_int(insert.s, 3, flags);
					sqlite3_bind_int64(insert.s, 4, f.textLength);
					sqlite3_bind_int64(insert.s, 5, f.lines);
					sqlite3_bind_int64(insert.s, 6, f.size);
					sqlite3_bind_int64(insert.s, 7, f.imageSize);
					sqlite3_bind_text(insert.s, 8, joined.c_str(), (int)joined.size(), SQLITE_TRANSIENT);
					if (sqlite3_step(insert.s) != SQLITE_DONE)
					{
						error = sqlite3_errmsg(db);
						ok = false;
					}
					sqlite3_reset(insert.s);
				}
			}

			if (!ok)
			{
				std::string ignored;
				Exec(db, "ROLLBACK", ignored);
				return false;
			}
			if (!Exec(db, "COMMIT", error))
			{
				std::string ignored;
				Exec(db, "ROLLBACK", ignored);
				return false;
			}
		}

		return true;
	}

	bool LoadClips(sqlite3* db, bool withStats, std::vector<ClipFacts>& out, std::string& error)
	{
		out.clear();

		const char* sql = withStats ?
			"SELECT m.lID, m.clipOrder, m.lDate, m.lastCopyDate, m.lastPasteDate, m.lParentID, m.lShortCut, m.lDontAutoDelete, "
			"m.stickyClipOrder, m.stickyClipGroupOrder, m.sourceApp, m.fromNetwork, substr(m.mText, 1, 300), "
			"EXISTS(SELECT 1 FROM CopyBuffers b WHERE b.lClipID = m.lID), "
			"s.clipID, s.kind, s.flags, s.textLength, s.lineCount, s.dataSize, s.formats, s.imageSize "
			"FROM Main m LEFT JOIN ClipStats s ON s.clipID = m.lID WHERE m.bIsGroup = 0 ORDER BY m.clipOrder DESC, m.lID DESC"
			:
			"SELECT m.lID, m.clipOrder, m.lDate, m.lastCopyDate, m.lastPasteDate, m.lParentID, m.lShortCut, m.lDontAutoDelete, "
			"m.stickyClipOrder, m.stickyClipGroupOrder, m.sourceApp, m.fromNetwork, substr(m.mText, 1, 300), "
			"EXISTS(SELECT 1 FROM CopyBuffers b WHERE b.lClipID = m.lID) "
			"FROM Main m WHERE m.bIsGroup = 0 ORDER BY m.clipOrder DESC, m.lID DESC";

		Statement st;
		if (!st.Prepare(db, sql, error))
			return false;

		int rc;
		while ((rc = sqlite3_step(st.s)) == SQLITE_ROW)
		{
			sqlite3_stmt* s = st.s;
			ClipFacts f;
			f.id = sqlite3_column_int(s, 0);
			f.order = sqlite3_column_double(s, 1);
			f.created = sqlite3_column_int64(s, 2);
			f.copied = (std::max)(f.created, (Int64)sqlite3_column_int64(s, 3));
			f.used = sqlite3_column_int64(s, 4);

			if (sqlite3_column_int(s, 5) > 0)
				f.protection = Protection::Group;
			else if (sqlite3_column_int(s, 6) != 0)
				f.protection = Protection::Shortcut;
			else if (sqlite3_column_int(s, 7) != 0)
				f.protection = Protection::NeverAutoDelete;
			else if (sqlite3_column_type(s, 8) == SQLITE_NULL || sqlite3_column_double(s, 8) != NotSticky ||
				sqlite3_column_type(s, 9) == SQLITE_NULL || sqlite3_column_double(s, 9) != NotSticky)
				f.protection = Protection::Sticky;
			else if (sqlite3_column_int(s, 13) != 0)
				f.protection = Protection::CopyBuffer;

			f.app = ColumnText(s, 10);
			f.originKnown = sqlite3_column_type(s, 11) != SQLITE_NULL;
			f.fromNetwork = sqlite3_column_int(s, 11) != 0;
			f.description = ColumnText(s, 12);

			if (withStats && sqlite3_column_type(s, 14) != SQLITE_NULL)
			{
				f.statsValid = true;
				f.kind = sqlite3_column_int(s, 15);
				const int flags = sqlite3_column_int(s, 16);
				f.hasText = (flags & 1) != 0;
				f.hasImage = (flags & 2) != 0;
				f.hasFiles = (flags & 4) != 0;
				f.onlyImage = (flags & 8) != 0;
				f.textLength = sqlite3_column_int64(s, 17);
				f.lines = sqlite3_column_int64(s, 18);
				f.size = sqlite3_column_int64(s, 19);
				f.formats = ColumnText(s, 20);
				f.imageSize = sqlite3_column_int64(s, 21);
			}

			out.push_back(std::move(f));
		}

		if (rc != SQLITE_DONE)
		{
			// a partial list would give wrong counts for the limits
			error = sqlite3_errmsg(db);
			out.clear();
			return false;
		}
		return true;
	}

	bool LoadClipText(sqlite3* db, int clipId, std::wstring& out)
	{
		out.clear();
		std::string error;
		Statement st;
		if (!st.Prepare(db,
			"SELECT strClipBoardFormat, ooData FROM Data WHERE lParentID = ? AND strClipBoardFormat IN ('CF_UNICODETEXT', 'CF_TEXT') "
			"ORDER BY strClipBoardFormat = 'CF_UNICODETEXT' DESC LIMIT 1", error))
			return false;

		sqlite3_bind_int(st.s, 1, clipId);
		if (sqlite3_step(st.s) != SQLITE_ROW || sqlite3_column_type(st.s, 1) == SQLITE_NULL)
			return false;

		const bool unicode = ColumnText(st.s, 0) == L"CF_UNICODETEXT";
		const void* blob = sqlite3_column_blob(st.s, 1);
		const int bytes = sqlite3_column_bytes(st.s, 1);
		if (blob == NULL && (bytes > 0 || sqlite3_errcode(db) == SQLITE_NOMEM))
			return false;
		if (blob == NULL || bytes <= 0)
			return true;

		if (unicode)
		{
			const wchar_t* w = (const wchar_t*)blob;
			size_t len = 0;
			const size_t max = bytes / sizeof(wchar_t);
			while (len < max && w[len] != 0)
				len++;
			out.assign(w, len);
		}
		else
		{
			const char* a = (const char*)blob;
			int len = 0;
			while (len < bytes && a[len] != 0)
				len++;
			if (len > 0)
			{
				int wide = ::MultiByteToWideChar(CP_ACP, 0, a, len, NULL, 0);
				if (wide <= 0)
					return false;
				out.resize(wide);
				::MultiByteToWideChar(CP_ACP, 0, a, len, &out[0], wide);
			}
		}
		return true;
	}

	TextLoader MakeDbTextLoader(sqlite3* db)
	{
		return [db](const ClipFacts& clip, std::wstring& out)
		{
			return LoadClipText(db, clip.id, out);
		};
	}

	bool KeepOnlyDeletable(sqlite3* db, std::vector<int>& ids, std::string& error)
	{
		Statement st;
		if (!st.Prepare(db,
			"SELECT 1 FROM Main WHERE lID = ? AND bIsGroup = 0 AND IFNULL(lShortCut, 0) = 0 AND IFNULL(lParentID, 0) <= 0 "
			"AND IFNULL(lDontAutoDelete, 0) = 0 AND stickyClipOrder = -(2147483647) AND stickyClipGroupOrder = -(2147483647) "
			"AND NOT EXISTS (SELECT 1 FROM CopyBuffers WHERE lClipID = Main.lID) "
			// the row of a clip is inserted before its data, leave clips alone that may still be in the middle of being saved
			"AND MAX(IFNULL(lDate, 0), IFNULL(lastCopyDate, 0)) <= CAST(strftime('%s', 'now') AS INTEGER) - 2", error))
			return false;

		std::vector<int> result;
		for (int id : ids)
		{
			sqlite3_reset(st.s);
			sqlite3_bind_int(st.s, 1, id);
			int rc = sqlite3_step(st.s);
			if (rc == SQLITE_ROW)
				result.push_back(id);
			else if (rc != SQLITE_DONE)
			{
				error = sqlite3_errmsg(db);
				return false;
			}
		}
		ids.swap(result);
		return true;
	}

	namespace
	{
		std::atomic<int> clipWrites{ 0 };
	}

	ClipWriteScope::ClipWriteScope()
	{
		clipWrites++;
	}

	ClipWriteScope::~ClipWriteScope()
	{
		clipWrites--;
	}

	bool ClipWritesInProgress()
	{
		return clipWrites.load() > 0;
	}

	bool DataVersion(sqlite3* db, Int64& out, std::string& error)
	{
		Statement st;
		if (!st.Prepare(db, "PRAGMA data_version", error))
			return false;
		if (sqlite3_step(st.s) != SQLITE_ROW)
		{
			error = sqlite3_errmsg(db);
			return false;
		}
		out = sqlite3_column_int64(st.s, 0);
		return true;
	}

	DeleteResult DeleteClips(sqlite3* db, Int64 dataVersion, std::vector<int>& ids, std::vector<int>& imageIds,
		const std::function<bool()>& rulesUnchanged, std::string& error)
	{
		std::vector<int> candidates, imageCandidates;
		candidates.swap(ids);
		imageCandidates.swap(imageIds);

		// from here on no other connection can commit until this transaction has ended
		if (!Exec(db, "BEGIN IMMEDIATE", error))
			return DeleteResult::Failed;

		auto rollback = [db](DeleteResult result)
		{
			std::string ignored;
			Exec(db, "ROLLBACK", ignored);
			return result;
		};

		Int64 now = 0;
		if (!DataVersion(db, now, error))
			return rollback(DeleteResult::Failed);
		// no other connection can commit now, so a clip that is not being written at this point
		// was either complete when the plan was made or has changed the data version since
		if (now != dataVersion || ClipWritesInProgress() || (rulesUnchanged && !rulesUnchanged()))
			return rollback(DeleteResult::Changed);

		if (!KeepOnlyDeletable(db, candidates, error) || !KeepOnlyDeletable(db, imageCandidates, error))
			return rollback(DeleteResult::Failed);

		auto runForEach = [db, &error](const char* sql, const std::vector<int>& clips)
		{
			Statement st;
			if (!st.Prepare(db, sql, error))
				return false;
			for (int id : clips)
			{
				sqlite3_reset(st.s);
				sqlite3_bind_int(st.s, 1, id);
				if (sqlite3_step(st.s) != SQLITE_DONE)
				{
					error = sqlite3_errmsg(db);
					return false;
				}
			}
			return true;
		};

		// The CRC is how Ditto recognizes a copy it already has. It has to go together with the image, or
		// copying the same thing again would bring back the clip without its image
		if (!runForEach("DELETE FROM Main WHERE lID = ?", candidates) ||
			!runForEach("DELETE FROM Data WHERE lParentID = ? AND strClipBoardFormat COLLATE NOCASE IN ('CF_DIB', 'CF_DIBV5', 'PNG', 'CF_BITMAP')", imageCandidates) ||
			!runForEach("UPDATE Main SET CRC = NULL WHERE lID = ?", imageCandidates))
			return rollback(DeleteResult::Failed);

		if (!Exec(db, "COMMIT", error))
			return rollback(DeleteResult::Failed);

		ids.swap(candidates);
		imageIds.swap(imageCandidates);
		return DeleteResult::Done;
	}

	void MakeCancellable(sqlite3* db, const std::atomic<bool>* cancel)
	{
		if (cancel == nullptr)
			return;

		void* flag = const_cast<std::atomic<bool>*>(cancel);
		sqlite3_busy_handler(db, [](void* p, int tries) -> int
		{
			const int waitMs = 20;
			if (static_cast<std::atomic<bool>*>(p)->load() || tries > 60000 / waitMs)
				return 0;
			sqlite3_sleep(waitMs);
			return 1;
		}, flag);
		sqlite3_progress_handler(db, 1000, [](void* p) -> int
		{
			return static_cast<std::atomic<bool>*>(p)->load() ? 1 : 0;
		}, flag);
	}
}
