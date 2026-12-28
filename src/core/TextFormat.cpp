#include "core/TextFormat.h"

#include <locale.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include "core/IniFile.h"
#include "core/String.h"
#include "core/StringTable.h"
#include "game/GameGlobals.h"

enum {
    TEXT_CAPACITY = 4095,
};

// ---- The text formatter

static bool TextTranslates(const TextFormatter* formatter) {
    return g_pStringTable != NULL && formatter->m_language != LANGUAGE_ENGLISH_US;
}

static void DeleteStringTable(TextFormatter* formatter) {
    StringTable* table = formatter->m_stringTable;
    if (table != NULL) {
        delete table;
        formatter->m_stringTable = NULL;
    }
}

static void ReserveText(String* text, int capacity) {
    int length = text->Length();
    if (text->Capacity() < capacity) {
        text->Reallocate(capacity);
    }
    text->Header()->length = capacity;
    text->Header()->length = length;
}

static void SwapTexts(String** a, String** b) {
    String* t = *a;
    *a = *b;
    *b = t;
}

TextFormatter::TextFormatter() {
    ReserveText(&m_format, TEXT_CAPACITY);
    ReserveText(&m_text, TEXT_CAPACITY);
    m_language = LANGUAGE_ENGLISH_US;
    m_stringTable = NULL;
    m_outputSize = 0;
    m_output = NULL;
    m_tokenPrefix = '@';
#if !defined(PIRATES_LINUX)
    setlocale(LC_CTYPE, "");
#endif
    // Linux keeps the "C" locale: under glibc's Turkish or Azeri LC_CTYPE, strcasecmp("I", "i") is not 0 and every
    // case-insensitive compare of the game's and the effect compiler's identifiers breaks. Nothing here needs more
    // than "C" (no multibyte conversion; bytes above 127 are not letters in the UTF-8 locales either).
}

// Reads the tokens from text.ini: a [group] per token, its Type = __NUM ... __PLUR (anything else is a __STR), and
// for a __VAR its Value lines.
bool TextFormatter::LoadTokens(const char* iniPath) {
    String text;
    IniFile ini;
    bool loaded = iniPath != NULL;
    if (loaded && (loaded = ini.Load(iniPath)) != false) {
        ClearVariables();
        for (unsigned int i = 0; i < ini.m_groups.GetSize(); i++) {
            TextVariable* variable = new TextVariable;
            if (i < ini.m_groups.GetSize()) {
                text = ini.m_groups.GetAt(i)->name;
            }
            variable->name = text.m_chars;
            ini.SetGroup(text.m_chars);
            ini.GetString("Type", &text);
            if (_stricmp(text.m_chars, "__NUM") == 0) {
                variable->kind = TTK_NUMBER;
            } else if (_stricmp(text.m_chars, "__STR") == 0) {
                variable->kind = TTK_STRING;
            } else if (_stricmp(text.m_chars, "__CHAR") == 0) {
                variable->kind = TTK_CHAR;
            } else if (_stricmp(text.m_chars, "__VAR") == 0) {
                variable->kind = TTK_LIST;
                IniGroup* group = ini.m_current;
                text = "Value";
                for (unsigned int k = 0; k < group->keys.GetSize(); k++) {
                    IniKey* key = group->keys.GetAt(k);
                    if (_stricmp(text.m_chars, key->name.m_chars) == 0) {
                        key->value.Unescape();
                        TextVariable_AddValue(variable, &key->value);
                    }
                }
            } else if (_stricmp(text.m_chars, "__GEN") == 0) {
                variable->kind = TTK_GENERIC;
            } else if (_stricmp(text.m_chars, "__PER") == 0) {
                variable->kind = TTK_PERSON;
            } else if (_stricmp(text.m_chars, "__MALE") == 0) {
                variable->kind = TTK_MALE;
            } else if (_stricmp(text.m_chars, "__MP") == 0) {
                variable->kind = TTK_MALE_PLURAL;
            } else if (_stricmp(text.m_chars, "__FEMALE") == 0) {
                variable->kind = TTK_FEMALE;
            } else if (_stricmp(text.m_chars, "__FP") == 0) {
                variable->kind = TTK_FEMALE_PLURAL;
            } else if (_stricmp(text.m_chars, "__NEUTER") == 0) {
                variable->kind = TTK_NEUTER;
            } else if (_stricmp(text.m_chars, "__NP") == 0) {
                variable->kind = TTK_NEUTER_PLURAL;
            } else if (_stricmp(text.m_chars, "__SING") == 0) {
                variable->kind = TTK_SINGULAR;
            } else if (_stricmp(text.m_chars, "__PLUR") == 0) {
                variable->kind = TTK_PLURAL;
            } else {
                variable->kind = TTK_STRING;
            }
            m_variables.Add(variable);
        }
        if (m_variables.GetEffectiveSize() != 0) {
            qsort(m_variables.GetBase(), m_variables.GetSize(), sizeof(TextVariable*),
                  CompareVariableNamesDescending);
        }
    }
    text.Free();
    return loaded;
}

void TextFormatter::SelectDefaultLanguage(bool useBlockCache) {
    int language = LANGUAGE_ENGLISH_US;
    switch (PRIMARYLANGID(GetUserDefaultLangID())) {
    case LANG_GERMAN:
        language = LANGUAGE_GERMAN;
        break;
    case LANG_ENGLISH:
        language = LANGUAGE_ENGLISH_US;
        switch (SUBLANGID(GetUserDefaultLangID())) {
        case SUBLANG_ENGLISH_UK:
            if (HasStringTable(LANGUAGE_ENGLISH_UK)) {
                language = LANGUAGE_ENGLISH_UK;
            }
            break;
        case SUBLANG_ENGLISH_CAN:
            if (HasStringTable(LANGUAGE_ENGLISH_CANADA)) {
                language = LANGUAGE_ENGLISH_CANADA;
            }
            break;
        }
        break;
    case LANG_SPANISH:
        language = LANGUAGE_SPANISH;
        break;
    case LANG_FRENCH:
        language = LANGUAGE_FRENCH;
        break;
    case LANG_ITALIAN:
        language = LANGUAGE_ITALIAN;
        break;
    case LANG_DUTCH:
        language = LANGUAGE_DUTCH;
        break;
    case LANG_PORTUGUESE:
        language = LANGUAGE_PORTUGUESE;
        if (SUBLANGID(GetUserDefaultLangID()) == SUBLANG_PORTUGUESE_BRAZILIAN &&
            HasStringTable(LANGUAGE_PORTUGUESE_BRAZIL)) {
            language = LANGUAGE_PORTUGUESE_BRAZIL;
        }
        break;
    }
    if (!HasStringTable(language)) {
        language = LANGUAGE_ENGLISH_US;
    }
    SetLanguage(language, useBlockCache);
}

void TextFormatter::SetLanguage(int language, bool useBlockCache) {
    String fileName;
    m_language = language;
    GetStringTableName(language, &fileName);
    if (fileName.Length() != 0 && AssetExists(fileName.m_chars)) {
        if (m_stringTable == NULL) {
            m_stringTable = new StringTable;
        }
        if (m_stringTable->Open(&fileName, useBlockCache, true) != STE_OK) {
            DeleteStringTable(this);
            g_pStringTable = NULL;
        }
    } else {
        DeleteStringTable(this);
    }
}

void TextFormatter::GetStringTableName(int language, String* name) {
    switch (language) {
    case LANGUAGE_DUTCH:
        *name = "str_NLD.STR";
        return;
    case LANGUAGE_ENGLISH_US:
        *name = "str_ENU.STR";
        return;
    case LANGUAGE_ENGLISH_UK:
        *name = "str_ENG.STR";
        return;
    case LANGUAGE_ENGLISH_CANADA:
        *name = "str_ENC.STR";
        return;
    case LANGUAGE_FRENCH:
        *name = "str_FRA.STR";
        return;
    case LANGUAGE_GERMAN:
        *name = "str_DEU.STR";
        return;
    case LANGUAGE_ITALIAN:
        *name = "str_ITA.STR";
        return;
    case LANGUAGE_PORTUGUESE:
        *name = "str_PTG.STR";
        return;
    case LANGUAGE_PORTUGUESE_BRAZIL:
        *name = "str_PTB.STR";
        return;
    case LANGUAGE_SPANISH:
        *name = "str_ESP.STR";
        return;
    }
    name->Clear();
}

String TextFormatter::GetLanguageCode() {
    String code;
    switch (m_language) {
    case LANGUAGE_DUTCH:
        code = "nld";
        break;
    case LANGUAGE_ENGLISH_US:
        code = "enu";
        break;
    case LANGUAGE_ENGLISH_UK:
        code = "eng";
        break;
    case LANGUAGE_ENGLISH_CANADA:
        code = "enc";
        break;
    case LANGUAGE_FRENCH:
        code = "fra";
        break;
    case LANGUAGE_GERMAN:
        code = "deu";
        break;
    case LANGUAGE_ITALIAN:
        code = "ita";
        break;
    case LANGUAGE_PORTUGUESE:
        code = "ptg";
        break;
    case LANGUAGE_PORTUGUESE_BRAZIL:
        code = "ptb";
        break;
    case LANGUAGE_SPANISH:
        code = "esp";
        break;
    }
    return code;
}

// A language with no string table name counts as present.
bool TextFormatter::HasStringTable(int language) {
    String fileName;
    GetStringTableName(language, &fileName);
    return fileName.Length() == 0 || AssetExists(fileName.m_chars);
}

// The token the text starts with; a token matches when the text begins with its name.
int TextFormatter::FindVariable(const char* text) {
    for (unsigned int i = 0; i < m_variables.GetSize(); i++) {
        const String& name = m_variables.GetAt(i)->name;
        if (_strnicmp(name.m_chars, text, name.Length()) == 0) {
            return (int)i;
        }
    }
    return -1;
}

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
char* TextFormatter::SetTextArgs(const char* format, ...) {
#else
char* TextFormatter::SetText(const char* format, ...) {
#endif
    va_list args;
    va_start(args, format);
    return FormatV(format, args, false);
}

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
char* TextFormatter::AppendTextArgs(const char* format, ...) {
#else
char* TextFormatter::AppendText(const char* format, ...) {
#endif
    va_list args;
    va_start(args, format);
    return FormatV(format, args, true);
}

char* TextFormatter::FormatV(const char* format, va_list args, bool append) {
    String* out = &m_text;
    String* in = &m_format;
    *in = format;
    String* result = in;
    if (in->Length() != 0) {
        ExpandTokens(&in, &out, args);
        if (TextTranslates(this)) {
            Translate(&in, &out);
            ResolvePlaceholders(&in, &out);
        }
        result = out;
    }
    OnTextFormatted(result);
    if (m_output != NULL) {
        if (append) {
            strncat(m_output, result->m_chars, m_outputSize - strlen(m_output) - 1);
        } else {
            strncpy(m_output, result->m_chars, m_outputSize - 1);
        }
    }
    return result->m_chars;
}

static const char* GenderSuffix(int gender, bool plural) {
    switch (gender) {
    case NG_MALE:
        return plural ? "__MALE_PLURAL" : "__MALE";
    case NG_FEMALE:
        return plural ? "__FEMALE_PLURAL" : "__FEMALE";
    case NG_NEUTER:
        return plural ? "__NEUTER_PLURAL" : "__NEUTER";
    }
    return NULL;
}

// The suffix of a name token's placeholder, from the token's kind and the record's gender and plural flag.
static const char* NamePlaceholderSuffix(int kind, const NameRecord* record) {
    switch (kind) {
    case TTK_GENERIC:
        return GenderSuffix(record->gender, record->plural != 0);
    case TTK_PERSON:
        if (record->gender == NG_FEMALE) {
            return "__FEMALE";
        }
        if (record->gender == NG_MALE) {
            return "__MALE";
        }
        return NULL;
    case TTK_MALE:
        return "__MALE";
    case TTK_FEMALE:
        return "__FEMALE";
    case TTK_NEUTER:
        return "__NEUTER";
    case TTK_MALE_PLURAL:
        return "__MALE_PLURAL";
    case TTK_FEMALE_PLURAL:
        return "__FEMALE_PLURAL";
    case TTK_NEUTER_PLURAL:
        return "__NEUTER_PLURAL";
    case TTK_SINGULAR:
        return GenderSuffix(record->gender, false);
    case TTK_PLURAL:
        return GenderSuffix(record->gender, true);
    }
    return NULL;
}

// Writes the text of in into out with each token replaced by its argument. To translate, an argument is kept aside
// instead and a placeholder written: @__NUM<n>, @__STR<n>, @__CHAR<n>, @<token><gender suffix><n>, with n the
// argument's number in its list. A number 1 stays in the text, so that the translation can agree with it.
void TextFormatter::ExpandTokens(String** in, String** out, va_list args) {
    int position = (*in)->Find(m_tokenPrefix);
    if (position == -1) {
        SwapTexts(in, out);
        return;
    }
    m_numbers.RemoveAll();
    m_strings.RemoveAll();
    m_names.RemoveAll();
    (*out)->Clear();
    do {
        **out += (*in)->Left(position);
        **in = (*in)->Mid(position + 1, (*in)->Length() - (position + 1));

        int index = FindVariable((*in)->m_chars);
        if (index < 0) {
            (*out)->AppendChar(m_tokenPrefix);
        } else {
            TextVariable* variable = m_variables.GetAt(index);
            const String* value = NULL;
            switch (variable->kind) {
            case TTK_NUMBER: {
                int number = va_arg(args, int);
                if (!TextTranslates(this)) {
                    g_numberText.Format("%d", number);
                    value = &g_numberText;
                } else if (number == 1) {
                    **out += "1";
                } else {
                    g_numberText.Format("%d", m_numbers.GetSize());
                    m_numbers.Add(number);
                    (*out)->AppendChar(m_tokenPrefix);
                    **out += "__NUM";
                    value = &g_numberText;
                }
                break;
            }
            case TTK_STRING:
                if (TextTranslates(this)) {
                    g_numberText.Format("%d", m_strings.GetSize());
                    String* text = new String;
                    *text = va_arg(args, const char*);
                    m_strings.AddFirstEmpty(text);
                    (*out)->AppendChar(m_tokenPrefix);
                    **out += "__STR";
                    value = &g_numberText;
                } else {
                    **out += va_arg(args, const char*);
                }
                break;
            case TTK_CHAR:
                if (TextTranslates(this)) {
                    g_numberText.Format("%d", m_numbers.GetSize());
                    m_numbers.Add((char)va_arg(args, int));
                    (*out)->AppendChar(m_tokenPrefix);
                    **out += "__CHAR";
                    value = &g_numberText;
                } else {
                    (*out)->AppendChar((char)va_arg(args, int));
                }
                break;
            case TTK_LIST: {
                // Defense in depth: the list is made by the token's first value (values is NULL until then), and the
                // argument indexes it unchecked -- a format string assuming more values than text.ini's token has
                // would read past the array. Clamp into the list; leave the token empty when there is none.
                int listIndex = va_arg(args, int);
                if (variable->values != NULL) {
                    int listCount = variable->values->GetSize();
                    if (listCount > 0) {
                        if (listIndex < 0) {
                            listIndex = 0;
                        } else if (listIndex >= listCount) {
                            listIndex = listCount - 1;
                        }
                        value = variable->values->GetBase() + listIndex;
                    }
                }
                break;
            }
            case TTK_GENERIC:
            case TTK_PERSON:
            case TTK_MALE:
            case TTK_FEMALE:
            case TTK_NEUTER:
            case TTK_MALE_PLURAL:
            case TTK_FEMALE_PLURAL:
            case TTK_NEUTER_PLURAL:
            case TTK_SINGULAR:
            case TTK_PLURAL: {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                const NameRecord* record = va_arg(args, const NameRecord*);
#else
                const NameRecord* record = &va_arg(args, NameRecord);
#endif
                if (!TextTranslates(this)) {
                    value = &record->text;
                    break;
                }
                g_numberText.Format("%d", m_names.GetSize());
                String* text = new String;
                *text = record->text;
                if (variable->kind <= TTK_PERSON) {
                    m_names.Add(text);
                } else {
                    m_names.AddFirstEmpty(text);
                }
                (*out)->AppendChar(m_tokenPrefix);
                **out += variable->name;
                const char* suffix = NamePlaceholderSuffix(variable->kind, record);
                if (suffix != NULL) {
                    **out += suffix;
                }
                value = &g_numberText;
                break;
            }
            }
            if (value != NULL) {
                **out += *value;
            }
            int nameLength = m_variables.GetAt(index)->name.Length();
            **in = (*in)->Mid(nameLength, (*in)->Length() - nameLength);
        }
        position = (*in)->Find(m_tokenPrefix);
    } while (position != -1);
    if ((*in)->Length() != 0) {
        **out += **in;
    }
}

// Translates the text in out from the string table, looked up by a hash of the text, into in; copies it there
// unchanged when the table has no entry for it.
void TextFormatter::Translate(String** in, String** out) {
    if (!TextTranslates(this)) {
        SwapTexts(in, out);
        return;
    }
    unsigned int hash = 0;
    for (const char* c = (*out)->m_chars; c != NULL && *c != '\0'; c++) {
        hash = hash * 33 + *c;
    }
    if (!g_pStringTable->Lookup(hash, *in)) {
        **in = **out;
    }
}

// The length of the gender suffix a name placeholder starts with, 0 when none.
static int PlaceholderSuffixLength(const char* text) {
    if (_strnicmp(text, "__NEUTER_PLURAL", 15) == 0) {
        return 15;
    }
    if (_strnicmp(text, "__NEUTER", 8) == 0) {
        return 8;
    }
    if (_strnicmp(text, "__MALE_PLURAL", 13) == 0) {
        return 13;
    }
    if (_strnicmp(text, "__MALE", 6) == 0) {
        return 6;
    }
    if (_strnicmp(text, "__FEMALE_PLURAL", 15) == 0) {
        return 15;
    }
    if (_strnicmp(text, "__FEMALE", 8) == 0) {
        return 8;
    }
    return 0;
}

// Fills the placeholders ExpandTokens left in the (translated) text of in with the arguments it kept aside.
void TextFormatter::ResolvePlaceholders(String** in, String** out) {
    if (!TextTranslates(this)) {
        SwapTexts(in, out);
        return;
    }
    int position = (*in)->Find(m_tokenPrefix);
    if (position == -1) {
        SwapTexts(in, out);
        return;
    }
    (*out)->Clear();
    do {
        **out += (*in)->Left(position);
        **in = (*in)->Mid(position + 1, (*in)->Length() - (position + 1));

        const char* text = (*in)->m_chars;
        if (_strnicmp(text, "__STR", 5) == 0) {
            String* string = m_strings.RemoveAt(text[5] - '0');
            **out += *string;
            delete string;
            **in = (*in)->Mid(6, (*in)->Length() - 6);
        } else if (_strnicmp(text, "__NUM", 5) == 0) {
            g_numberText.Format("%d", m_numbers.GetBase()[text[5] - '0']);
            **out += g_numberText;
            **in = (*in)->Mid(6, (*in)->Length() - 6);
        } else if (_strnicmp(text, "__CHAR", 6) == 0) {
            (*out)->AppendChar((char)m_numbers.GetBase()[text[6] - '0']);
            **in = (*in)->Mid(7, (*in)->Length() - 7);
        } else {
            int index = FindVariable(text);
            if (index < 0) {
                (*out)->AppendChar(m_tokenPrefix);
            } else {
                int nameLength = m_variables.GetAt(index)->name.Length();
                **in = (*in)->Mid(nameLength, (*in)->Length() - nameLength);
                int suffixLength = PlaceholderSuffixLength((*in)->m_chars);
                String* name = m_names.RemoveAt((*in)->m_chars[suffixLength] - '0');
                **out += *name;
                delete name;
                **in = (*in)->Mid(suffixLength + 1, (*in)->Length() - (suffixLength + 1));
            }
        }
        position = (*in)->Find(m_tokenPrefix);
    } while (position != -1);
    if ((*in)->Length() != 0) {
        **out += **in;
    }
}

TextFormatter::~TextFormatter() {
    Reset();
}

void TextFormatter::Reset() {
    for (unsigned int i = 0; i < m_names.GetSize(); i++) {
        delete m_names.RemoveAt(i);
    }
    m_names.RemoveAll();
    for (unsigned int i = 0; i < m_strings.GetSize(); i++) {
        delete m_strings.RemoveAt(i);
    }
    m_strings.RemoveAll();
    ClearVariables();
    m_numbers.RemoveAll();
    if (m_stringTable != NULL) {
        delete m_stringTable;
        m_stringTable = NULL;
    }
}

void TextFormatter::ClearVariables() {
    for (unsigned int i = 0; i < m_variables.GetSize(); i++) {
        TextVariable* variable = m_variables.RemoveAt(i);
        if (variable != NULL) {
            if (variable->values != NULL) {
                variable->values->RemoveAll();
                delete variable->values;
                variable->values = NULL;
            }
            delete variable;
        }
    }
    m_variables.RemoveAll();
}

// The names in descending order, for qsort.
int __cdecl CompareVariableNamesDescending(const void* a, const void* b) {
    const TextVariable* first = *static_cast<TextVariable* const*>(a);
    const TextVariable* second = *static_cast<TextVariable* const*>(b);
    return -strcmp(first->name.m_chars, second->name.m_chars);
}

void TextVariable_AddValue(TextVariable* variable, const String* value) {
    if (variable->values == NULL) {
        variable->values = new NiTArray<String>;
    }
    variable->values->Add(*value);
}

// ---- The game's formatter

enum {
    PIRATE_WORD_COUNT = 32,
    PIRATE_SPEECH_MIN_LENGTH = 32,  // shorter texts get the words but no interjection
    PIRATE_SPEECH_MAX_INDENT = 10,  // nor texts whose first word starts this far in
    CANADIAN_MIN_LENGTH = 21,
    CANADIAN_MIN_END = 11,          // the last word must end past this
};

// What the pirate says instead of the word at the same index of s_plainWords. Whole words only.
static String s_pirateWords[PIRATE_WORD_COUNT] = {
    "I be", "he be", "He be", "she be", "She be", "ye be", "Ye be", "we be", "We be", "they be", "They be",
    "be", "be", "be", "ye", "Ye", "yer", "Yer", "yers", "Yers", "aye!", "Aye!", "arrr!", "Arrr!", "mateys",
    "Mateys", "booty", "scurvy bilge rats", "scurvy dog", "Avast, ye scurvy dog, an' have at thee",
    "is full of lazy, scurvy landlubbers!",
    "hoist the yardarms, swab the decks, and batten down the hatches! It's time fer some plunderin'! Yarrr",
};
static String s_plainWords[PIRATE_WORD_COUNT] = {
    "I'm", "he's", "He's", "she's", "She's", "you're", "You're", "we're", "We're", "they're", "They're",
    "am", "is", "are", "you", "You", "your", "Your", "yours", "Yours", "yes", "Yes", "hmmm", "Hmmm", "lads",
    "Lads", "cargo", "slackers", "pathetic creature", "En Garde", "needs plundering.",
    "prepare to set sail for further adventures",
};

PiratesTextFormatter g_textFormatter;

String PiratesTextFormatter::GetLanguageCode() {
    String code;
    code = "_" + TextFormatter::GetLanguageCode();
    _strupr(code.m_chars);
    if (m_language == LANGUAGE_ENGLISH_CANADA) {
        code = "_ENU";
    }
    return code;
}

void PiratesTextFormatter::OnTextFormatted(String* text) {
    if (g_bTalkLikeAPirateDay) {
        for (int i = 0; i < PIRATE_WORD_COUNT; i++) {
            int pos;
            int start = 0;
            while ((pos = text->FindWord(s_plainWords[i].m_chars, start)) >= 0) {
                text->Delete(pos, s_plainWords[i].Length());
                text->Insert(pos, s_pirateWords[i].m_chars);
                start = pos + 1;
            }
        }
        if (text->Length() >= PIRATE_SPEECH_MIN_LENGTH) {
            int first = 0;
            while (first < text->Length() && !IsAlnumChar(text->m_chars[first])) {
                first++;
            }
            if (first < PIRATE_SPEECH_MAX_INDENT) {
                unsigned int hash = 0;
                for (const char* p = text->m_chars; p != NULL && *p != '\0'; p++) {
                    hash = hash * 33 + *p;
                }
                // Three texts in seven.
                if (hash % 7 <= 2) {
                    switch (hash & 3) {
                    case 0:
                        text->Insert(first, "Shiver me timbers! ");
                        return;
                    case 1:
                        text->Insert(first, "Arrr! ");
                        return;
                    case 2:
                        text->Insert(first, "Avast! ");
                        return;
                    case 3:
                        text->Insert(first, "Ahoy! ");
                        return;
                    }
                }
            }
        }
    } else if (m_language == LANGUAGE_ENGLISH_CANADA && text->Length() >= CANADIAN_MIN_LENGTH) {
        int last = text->Length() - 1;
        while (last >= 0 && !IsAlnumChar(text->m_chars[last])) {
            last--;
        }
        if (last >= CANADIAN_MIN_END) {
            text->Insert(last + 1, ", eh?");
        }
    }
}

void PiratesTextFormatter::GetStringTableName(int language, String* name) {
    if (language == LANGUAGE_ENGLISH_US) {
        name->Clear();
        return;
    }
    TextFormatter::GetStringTableName(language, name);
}

void PiratesTextFormatter::SelectDefaultLanguage(bool useBlockCache) {
    TextFormatter::SelectDefaultLanguage(useBlockCache);
    if (m_language >= LANGUAGE_ENGLISH_US && m_language <= LANGUAGE_ENGLISH_LAST) {
        SYSTEMTIME now;
        GetLocalTime(&now);
        if (now.wMonth == 9 && now.wDay == 19) {
            g_bTalkLikeAPirateDay = true;
            g_bCanadian = false;
        }
    }
    if (m_language == LANGUAGE_ENGLISH_CANADA) {
        if (!g_bCanadian) {
            SetLanguage(LANGUAGE_ENGLISH_US, useBlockCache);
        }
    } else if (g_bCanadian) {
        SetLanguage(LANGUAGE_ENGLISH_CANADA, useBlockCache);
    }
}

void ParseNameRecord(const String* line, NameRecord* name) {
    String part;
    int comma = line->ReverseFind(',');
    if (comma >= 0) {
        part = line->Left(comma);
        part.TrimStart();
        part.TrimEnd();
        name->text = part.m_chars;
        part = line->Mid(comma + 1, line->Length() - (comma + 1));
        part.TrimStart();
        part.TrimEnd();
        _strupr(part.m_chars);
        if (part.Find('M') >= 0) {
            name->gender = NG_MALE;
        } else if (part.Find('F') >= 0) {
            name->gender = NG_FEMALE;
        } else if (part.Find('N') >= 0) {
            name->gender = NG_NEUTER;
        }
        if (part.Find('S') >= 0) {
            name->plural = 0;
        } else if (part.Find('P') >= 0) {
            name->plural = 1;
        }
    } else {
        name->text = line->m_chars;
    }
}
