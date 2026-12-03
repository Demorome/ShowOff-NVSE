#include "SO_fn_Files.h"
#include "nvse/Utilities.h"

#include "config.hpp"
#include <tao/json.hpp>

#include <filesystem>
#include <fstream>

#include <shared_mutex>

#define SI_SUPPORT_IOSTREAMS
#include "SimpleIni.h"

#define TEST_JSON_READ_PERFORMANCE false
#include <vector>

namespace {
	class FileKey {
	protected:
		static bool __fastcall CopyToBuffer(char* apBuffer, uint32_t auiSize, const char* apSource, char*& arDot) noexcept {
			const uint32_t uiMaxSize = auiSize - 1;
			uint32_t i = 0;
			while (i < uiMaxSize) {
				char cChar = apSource[i];
				if (!cChar) [[unlikely]] {
					apBuffer[i] = 0;
					return true;
				}
				else [[likely]] {
					if (cChar == '.') [[unlikely]]
						arDot = &apBuffer[i];
					else if (cChar == '/') [[unlikely]]
						cChar = '\\';
					else [[likely]]
						cChar = tolower(cChar);

					apBuffer[i++] = cChar;
				}
			};
			apBuffer[i] = 0;
			return apSource[i] == 0;
		}

	public:
		NiFixedString	strKey;

		void SetKey(const char* apPath) noexcept {
			if (!apPath) [[unlikely]]
				return;
			
			char* pDot = nullptr;
			char cPath[MAX_PATH];
			if (CopyToBuffer(cPath, sizeof(cPath), apPath, pDot)) [[likely]]
				strKey = cPath;
		}

		FileKey() noexcept {};
		FileKey(const char* apPath) noexcept { SetKey(apPath); }
		FileKey(const NiFixedString&) = delete;
		FileKey(const FileKey& arOther) noexcept : strKey(arOther.strKey) {};
		FileKey(FileKey&& arOther) noexcept : strKey(std::move(arOther.strKey)) {};
	};

	struct NiFixedStringHasher {
		size_t operator()(const NiFixedString& p) const noexcept {
			return reinterpret_cast<size_t>(p.m_kHandle);
		}
	};

	struct NiFixedStringComparator {
		bool operator()(const NiFixedString& a, const NiFixedString& b) const noexcept {
			return a == b;
		}
	};

	template <class T>
	using UnorderedFSMap = std::unordered_map<NiFixedString, T, NiFixedStringHasher, NiFixedStringComparator>;

	template <class T>
	class CachedFileMap : protected UnorderedFSMap<T>, public std::shared_mutex {
	protected:
		T* __fastcall FindFile(const FileKey& arKey) noexcept {
			if (!arKey.strKey) [[unlikely]]
				return nullptr;

			auto it = this->find(arKey.strKey);
			if (it != this->end())
				return &it->second;
			return nullptr;
		}

	public:
		T* __fastcall AddFile(const FileKey& arKey, const T& arFile) noexcept {
			std::scoped_lock kLock(*this);
			return &this->emplace(arKey.strKey, std::move(arFile)).first->second;
		}

		bool __fastcall RemoveFile(const FileKey& arKey) noexcept {
			std::scoped_lock kLock(*this);
			return this->erase(arKey.strKey);
		}
	};
}

//Made by anhatthezoo, requested by Trooper.
bool Cmd_CreateFolder_Execute(COMMAND_ARGS) {
	*result = 0;
	char cFolderPath[MAX_PATH] = {}; // relative to "Fallout New Vegas" folder.
	if (ExtractArgsEx(EXTRACT_ARGS_EX, &cFolderPath) && cFolderPath[0]) {
		*result = std::filesystem::create_directories(GetFalloutDirectory() + cFolderPath);
	}
	return true;
}

#pragma region JSON

namespace JsonToNVSE {

	using valType = tao::json::type;
	using DefaultJsonValue = tao::json::value;
	using ConfigJsonValue = tao::config::value;
	using JsonValueVariant = std::variant<DefaultJsonValue, ConfigJsonValue>;
	using JsonValueVariant_ContainsRef = std::variant<std::reference_wrapper<DefaultJsonValue>, std::reference_wrapper<ConfigJsonValue>>;
	using JsonValueVariantRef = std::reference_wrapper<JsonValueVariant>;
	using NewJsonValueVariant_OrRef = std::variant <JsonValueVariantRef, JsonValueVariant>;

	class CachedJSONMap : public CachedFileMap<JsonValueVariant> {
	public:
		JsonValueVariant* __fastcall FindJSON(const FileKey& arFilePath) noexcept {
			std::scoped_lock kLock(*this);
			return FindFile(arFilePath);
		}
	};

	CachedJSONMap kJSONMap;

	static bool __fastcall IsValidUtf8(const char* string) noexcept
	{
		if (!string) {
			return true;
		}

		static constexpr unsigned char utf8_char_len[256] = {
		  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
		  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
		  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
		  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
		  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
		  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
		  2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
		  3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3, 4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0
		};

		const unsigned char* bytes = (const unsigned char*)string;
		while (*bytes)
		{
			unsigned char len = utf8_char_len[*bytes];
			if (len == 0) {
				return false;
			}
			for (unsigned char i = 1; i < len; ++i) {
				if ((bytes[i] & 0xC0) != 0x80) {
					return false;
				}
			}
			bytes += len;
		}

		return true;
	}

	static std::string __fastcall AnsiToUtf8(const char* ansiStr) noexcept
	{
		if (!ansiStr) {
			return "";
		}

		int wideCharSize = MultiByteToWideChar(CP_ACP, 0, ansiStr, -1, NULL, 0);
		if (wideCharSize == 0) {
			return "";
		}
		std::vector<wchar_t> wideStr(wideCharSize);

		MultiByteToWideChar(CP_ACP, 0, ansiStr, -1, &wideStr[0], wideCharSize);

		int utf8Size = WideCharToMultiByte(CP_UTF8, 0, &wideStr[0], -1, NULL, 0, NULL, NULL);
		if (utf8Size == 0) {
			return "";
		}
		std::string utf8Str(utf8Size - 1, 0);

		WideCharToMultiByte(CP_UTF8, 0, &wideStr[0], -1, &utf8Str[0], utf8Size, NULL, NULL);

		return utf8Str;
	}

	static std::string __fastcall Utf8ToAnsi(const char* utf8Str) noexcept
	{
		if (!utf8Str) {
			return "";
		}

		int wideCharSize = MultiByteToWideChar(CP_UTF8, 0, utf8Str, -1, NULL, 0);
		if (wideCharSize == 0) {
			return "";
		}
		std::vector<wchar_t> wideStr(wideCharSize);

		MultiByteToWideChar(CP_UTF8, 0, utf8Str, -1, &wideStr[0], wideCharSize);

		int ansiSize = WideCharToMultiByte(CP_ACP, 0, &wideStr[0], -1, NULL, 0, NULL, NULL);
		if (ansiSize == 0) {
			return "";
		}
		std::string ansiStr(ansiSize - 1, 0);

		WideCharToMultiByte(CP_ACP, 0, &wideStr[0], -1, &ansiStr[0], ansiSize, NULL, NULL);

		return ansiStr;
	}

	template< template< typename... > class Traits >
	ArrayElementL __fastcall BasicJsonValueToArrayElem(tao::json::basic_value<Traits> const& val)
	{
		ArrayElementL elem;
		if (val.is_string())
		{
			if (auto &string = val.get_string();
				!string.empty() && string[0] == '@')
			{
				//Assume form contained in string
				elem = TESForm::GetFormByNumericID(StringToRef(const_cast<char*>(string.data()) + 1));	//don't care if the string is modified here, it won't be used.
			}
			else //assume string
			{
				elem = _strdup(Utf8ToAnsi(string.c_str()).c_str());
			}
		}
		else if (val.is_null())
		{
			//NULL isn't representable in Obscript, so it'll be an invalid array.
			elem = static_cast<NVSEArrayVar*>(nullptr);
		}
		else if (val.is_number())
		{
			elem = val.template as<double>();
		}
		else if (val.is_boolean())
		{
			elem = val.get_boolean();
		}
		else {
			throw std::logic_error("SHOWOFF - GetArrayFromJSON: Non-Exhaustive if checks.");
		}
		return elem;
	}

	//Case 1: json val is 1-dimensional -> create 1D array
	//Case 2: json val is multidimensional -> create array with sub-arrays (use recursion)
	template< template< typename... > class Traits >
	NVSEArrayVar* __fastcall SubElementsToNVSEArray(tao::json::basic_value<Traits> const& val, Script* scriptObj)
	{
		NVSEArrayVar* resArr;
		if (auto const type = val.type();
			valType::ARRAY == type)
		{
			auto const& arr = val.get_array();
			Vector<ArrayElementL> arrData(arr.size());
			for (auto const& value : arr)
			{
				if (auto const eValType = value.type();
					valType::ARRAY == eValType || valType::OBJECT == eValType)
				{
					arrData.Append(ArrayElementL{ SubElementsToNVSEArray(value, scriptObj) }); //recursion
				}
				else
				{
					arrData.Append(BasicJsonValueToArrayElem(value));
				}
			}
			resArr = g_arrInterface->CreateArray(arrData.Data(), arr.size(), scriptObj);
		}
		else if (valType::OBJECT == type)
		{
			auto const& obj = val.get_object();
			resArr = g_arrInterface->CreateStringMap(nullptr, nullptr, 0, scriptObj);
			for (auto const& [key, value] : obj)
			{
				if (auto const eValType = value.type();
					valType::ARRAY == eValType || valType::OBJECT == eValType)
				{
					g_arrInterface->SetElement(resArr, ArrayElementL(key.c_str()), ArrayElementL(SubElementsToNVSEArray(value, scriptObj)));
				}
				else
				{
					g_arrInterface->SetElement(resArr, ArrayElementL(key.c_str()), BasicJsonValueToArrayElem(value));
				}
			}
		}
		else
		{
			throw std::logic_error("SHOWOFF - SubElementsToNVSEArray: Function called with invalid json object type.");
		}
		return resArr;
	}

	//Single-element JSON is valid
	//Single array/object is also valid
	//Otherwise, for multiple arrays/objects, you need to wrap in an array/object.
	template< template< typename... > class Traits >
	ArrayElementL __fastcall GetNVSEFromJSON(tao::json::basic_value<Traits> const& val, Script* scriptObj) noexcept
	{
		if (auto const type = val.type();
			valType::ARRAY == type || valType::OBJECT == type)
		{
			return SubElementsToNVSEArray(val, scriptObj);
		}

		//return single element (NOT in an array).
		return BasicJsonValueToArrayElem(val);
	}

	enum Parser : uint32_t
	{
		kParser_JSON = 0, kParser_JAXN, kParser_TaoConfig,
		kParser_Invalid
	};

	static constexpr JsonValueVariant& __fastcall GetRef(NewJsonValueVariant_OrRef &jsonArg) noexcept
	{
		return *std::visit(overloaded{
			[](JsonValueVariantRef& json) -> JsonValueVariant* {
				return &json.get();
			},
			[](JsonValueVariant& json) -> JsonValueVariant* {
				return &json;
			}
		}, jsonArg);
	}

	static const char* __fastcall GetTypeString(const JsonValueVariant& jsonVal) noexcept
	{
		return std::visit(overloaded{
			[](const DefaultJsonValue& json) -> const char* {
				return "DefaultJsonValue";
			},
			[](const ConfigJsonValue& json) -> const char* {
				return "ConfigJsonValue";
			},
			[](const auto&& json) -> const char* {
				return "Unknown";
			}
		}, jsonVal);
	}

	static JsonValueVariant __fastcall ReadJson_Unsafe(const Parser parser, const std::string& JSON_Path)
	{
		JsonValueVariant retn;
		switch (parser)
		{
		case kParser_JSON:
			retn = tao::json::from_file(JSON_Path);
			break;
		case kParser_JAXN:
			retn = tao::json::jaxn::from_file(JSON_Path);
			break;
		case kParser_TaoConfig:
			retn = tao::config::from_file(JSON_Path);
			break;
		case kParser_Invalid:
		default:
			throw std::logic_error("SHOWOFF - ReadJSONWithParser >> somehow reached invalid case in Switch statement.");
		}
		return retn;
	}

	//MUST be called with valid Parser type.
	static std::optional<NewJsonValueVariant_OrRef> __fastcall ReadJSONWithParser(
		const Parser parser,
		const std::string &JSON_FullPath,
		const std::string_view relativePath,
		const std::string_view& funcName,
		const bool cache,
		PluginExpressionEvaluator *eval = {}) noexcept
	{
		if (auto const cachedRef = kJSONMap.FindJSON(relativePath.data()))
		{
			return std::ref(*cachedRef);
		}

		try
		{
			auto parsedJson = ReadJson_Unsafe(parser, JSON_FullPath);
			if (!cache)
				return parsedJson;

			return std::ref(*kJSONMap.AddFile(relativePath.data(), std::move(parsedJson)));
		}
		catch (tao::pegtl::parse_error& e)
		{
			if (eval)
				eval->Error("Failed to parse file (%s)", e.what());
			else
				Console_Print("%s >> Could not parse JSON file, likely due to invalid formatting.", funcName.data());
			_MESSAGE("ReadArrayFromJSONFile >> PARSE ERROR (%s)", e.what());
		}
		catch (std::filesystem::filesystem_error& e)
		{
			if (eval)
				eval->Error("File not found (%s)", e.what());
			else
				Console_Print("%s >> Could not find JSON file.", funcName.data());
			_MESSAGE("ReadArrayFromJSONFile >> FILE NOT FOUND (%s)", e.what());
		}
		return {};
	}

	static std::optional<JsonValueVariant_ContainsRef> __fastcall GetJSONValueAtJSONPointer(const JsonValueVariant &value,
		const std::string& jsonPointer, const std::string_view& funcName, PluginExpressionEvaluator* eval = {}) noexcept
	{
		try
		{
			return std::visit([&](auto&& val) -> JsonValueVariant_ContainsRef {
				return val.at(tao::json::pointer(jsonPointer));
				//todo: ensure this always returns a valid value, or a caught exception!
				//TODO: also ensure it isn't making a copy!
				}, const_cast<JsonValueVariant&>(value));
		}
		catch (const std::runtime_error& e)
		{
			if (eval)
				eval->Error("Invalid JSON pointer arg (%s).", e.what());
			else
				Console_Print("%s >> Invalid JSON pointer arg.", funcName.data());
			_MESSAGE("%s >> JSON POINTER ERROR (%s)", funcName.data(), e.what());
		}
		catch (const std::out_of_range& e)
		{
			if (eval)
				eval->Error("Invalid JSON pointer arg (out of range) (%s).", e.what());
			else
				Console_Print("%s >> Invalid JSON pointer arg.", funcName.data());
			_MESSAGE("%s >> JSON POINTER ERROR (OUT OF RANGE) (%s)", funcName.data(), e.what());
		}
		catch (const std::invalid_argument& e)
		{
			if (eval)
				eval->Error("Invalid JSON pointer arg (invalid arg) (%s).", e.what());
			else
				Console_Print("%s >> Invalid JSON pointer arg.", funcName.data());
			_MESSAGE("%s >> JSON POINTER ERROR (Invalid Arg) (%s)", funcName.data(), e.what());
		}
		return {};
	}

	//assume numeric or string element (from a Map/StringMap's keys).
	static std::string __fastcall ConvertKeyElemToStr(NVSEArrayElement& elem)
	{
		if (auto const type = elem.GetType();
			type == NVSEArrayVarInterface::kType_Numeric)
		{
			return std::to_string(elem.num);
		}
		else if (type == NVSEArrayVarInterface::kType_String)
		{
			if (IsValidUtf8(elem.str))
			{
				return elem.str;
			}
			else
			{
				return AnsiToUtf8(elem.str);
			}
		}
		throw std::logic_error("SHOWOFF - ConvertKeyElemToStr >> gave wrongly typed elem");
	}

	template< template< typename... > class Traits >
	static tao::json::basic_value<Traits> __fastcall BasicArrayElemToJsonValue(NVSEArrayElement& elem)
	{
		if (auto const type = elem.GetType();
			type == NVSEArrayVarInterface::kType_Numeric)
		{
			return tao::json::basic_value<Traits>(elem.num);
		}
		else if (type == NVSEArrayVarInterface::kType_Form)
		{
			return tao::json::basic_value<Traits>("@"s + RefToString(elem.form));
		}
		else if (type == NVSEArrayVarInterface::kType_String)
		{
			if (IsValidUtf8(elem.str))
			{
				return tao::json::basic_value<Traits>(std::string(elem.str));
			}
			else
			{
				return tao::json::basic_value<Traits>(AnsiToUtf8(elem.str));
			}
		}
		throw std::logic_error("SHOWOFF - BasicArrayElemToJsonValue >> Received wrongly typed elem.");
	}

	template< template< typename... > class Traits >
	static tao::json::basic_value<Traits> __fastcall GetJSONFromNVSE_Helper(NVSEArrayElement& elem) noexcept
	{
		tao::json::basic_value<Traits> value;
		if (elem.GetType() == NVSEArrayVarInterface::kType_Array)
		{
			if (!elem.arr)
			{
				value = tao::json::null;	//invalid array = json null
			}
			else
			{
				if (auto const arrType = g_arrInterface->GetContainerType(elem.arr);
					arrType == NVSEArrayVarInterface::ContainerTypes::kArrType_Array)
				{
					ArrayData const data = { elem.arr, true };
					value.reserve_array(data.size);
					for (uint32_t i = 0; i < data.size; i++)
					{
						if (auto const type = data.vals[i].GetType();
							type == NVSEArrayVarInterface::kType_Array)
						{
							value.emplace_back(GetJSONFromNVSE_Helper<Traits>(data.vals[i]));	//recursion
						}
						else
						{
							value.emplace_back(BasicArrayElemToJsonValue<Traits>(data.vals[i]));
						}
					}

				}
				else if (arrType == NVSEArrayVarInterface::ContainerTypes::kArrType_StringMap
					|| arrType == NVSEArrayVarInterface::ContainerTypes::kArrType_Map)		//if Map-type, convert numeric keys to string.
				{
					value = tao::json::empty_object;
					ArrayData const data = { elem.arr, false };
					for (uint32_t i = 0; i < data.size; i++)
					{
						if (auto const type = data.vals[i].GetType();
							type == NVSEArrayVarInterface::kType_Array)
						{
							value[ConvertKeyElemToStr(data.keys[i])] = GetJSONFromNVSE_Helper<Traits>(data.vals[i]);	//recursion
						}
						else
						{
							value[ConvertKeyElemToStr(data.keys[i])] = BasicArrayElemToJsonValue<Traits>(data.vals[i]);
						}
					}
				}
				else //invalid
				{
					value = tao::json::null;
				}
			}
		}
		else
		{
			value = BasicArrayElemToJsonValue<Traits>(elem);
		}
		return value;
	}

	//Parser arg determines the type of variant to return.
	//Assume elem and parser are valid.
	static JsonValueVariant __fastcall GetJSONFromNVSE(NVSEArrayElement &elem, Parser parser)
	{
		JsonValueVariant retn;
		switch (parser)
		{
		case kParser_JSON:
		case kParser_JAXN:
			retn = GetJSONFromNVSE_Helper<tao::json::traits>(elem);
			break;
		case kParser_TaoConfig:
			retn = GetJSONFromNVSE_Helper<tao::config::traits>(elem);
			break;
		default:
			throw std::logic_error("SHOWOFF - GetJSONFromNVSE >> Reached invalid default case");
		}
		return retn;
	}


	static bool __fastcall InsertValueAtJSONPointer(JsonValueVariant &baseVariant, JsonValueVariant &insertVariant, const std::string &jsonPointer,
		const std::string_view &funcName, PluginExpressionEvaluator* eval = {})
	{
		return std::visit([&]<typename T0, typename T1>(T0 &&base, T1 &&insert) -> bool {
			if constexpr (decay_equiv<T0, T1>::value)
			{
				try
				{
					std::scoped_lock kLock(kJSONMap);	//in case the baseJson was retrieved from the map.
					base.insert(tao::json::pointer(jsonPointer), insert);
					return true;
				}
				catch(std::exception &e)
				{
					if (eval)
						eval->Error("Invalid JSON pointer arg (%s)", e.what());
					else
						Console_Print("%s >> Invalid JSON pointer arg.", funcName.data());
					_MESSAGE("%s >> JSON POINTER ERROR (%s)", funcName.data(), e.what());
					return false;
				}
			}
			else
				throw std::logic_error(
					std::string("SHOWOFF - InsertValueAtJSONPointer >> both visitors should be of the same type.\n")
					+ std::string(" Type #1: ") + std::string(GetTypeString(baseVariant)) + std::string("\n")
					+ std::string(" Type #2: ") + std::string(GetTypeString(insertVariant))
					);
		}, baseVariant, insertVariant);
	}


	//return false in case of failure, for error reporting.
	static bool __fastcall TryReadFromJSONFile(PluginExpressionEvaluator& eval, Script* scriptObj) noexcept
	{
		std::string json_path_relative = eval.GetNthArg(0)->GetString();
		if (json_path_relative.empty())
			return false;
		std::string jsonPointer = "";	// the path in the JSON hierarchy, pass "" to get the root value.
		Parser parser = kParser_JSON;
		bool cache = false;
		if (auto const numArgs = eval.NumArgs();
			numArgs >= 2)
		{
			jsonPointer = eval.GetNthArg(1)->GetString();
			if (numArgs >= 3)
			{
				parser = static_cast<Parser>(eval.GetNthArg(2)->GetInt());
				if (parser >= kParser_Invalid)
					return false;
				if (numArgs >= 4)
				{
					cache = eval.GetNthArg(3)->GetBool();
				}
			}
		}

		auto [JSON_FullPath, relPath] = GetFullPath(std::move(json_path_relative));

		constexpr std::string_view funcName = { "ReadFromJSONFile" };
		bool success = false;
		if (auto jsonValOpt = ReadJSONWithParser(parser, JSON_FullPath, relPath, funcName, cache, &eval))
		{
			auto const jsonVal = GetRef(*jsonValOpt);
			if (auto const JsonRef = GetJSONValueAtJSONPointer(jsonVal, jsonPointer, funcName, &eval))
			{
				std::visit([scriptObj, &eval](auto&& val) {
					auto res = JsonToNVSE::GetNVSEFromJSON(val.get(), scriptObj);
					eval.AssignCommandResult(res);
					}, JsonRef.value());
				success = true;
			}
		}

		return success;
	}
}

bool Cmd_ReadFromJSONFile_Execute(COMMAND_ARGS)
{
#if TEST_JSON_READ_PERFORMANCE
	auto const start = std::chrono::high_resolution_clock::now();
#endif
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		JsonToNVSE::TryReadFromJSONFile(eval, scriptObj); //error reporting now happens inside the function.
	}
#if TEST_JSON_READ_PERFORMANCE
	auto const end = std::chrono::high_resolution_clock::now();
	auto const duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
	std::ofstream out("ReadFromJSONFile_Performance.txt", std::ios::app);
	out << duration.count() << " (ms)\n";
#endif

	return true;
}

bool Cmd_WriteToJSONFile_Execute(COMMAND_ARGS)
{
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		ArrayElementR elem;
		eval.GetNthArg(0)->GetElement(elem);
		if (!elem.IsValid())
			return true;
		std::string json_path_rel = eval.GetNthArg(1)->GetString();
		if (json_path_rel.empty())
			return true;
		std::string jsonPointer = "";	// the path in the JSON hierarchy, pass "" to get the root value.
		JsonToNVSE::Parser parser = JsonToNVSE::kParser_JSON;
		bool cache = false;
		bool saveFile = true;
		bool compact = false;
		switch (auto const numArgs = eval.NumArgs();
			numArgs)
		{
		case 7:
			compact = eval.GetNthArg(6)->GetBool();
			[[fallthrough]];
		case 6:
			saveFile = eval.GetNthArg(5)->GetBool();
			[[fallthrough]];
		case 5:
			cache = eval.GetNthArg(4)->GetBool();
			[[fallthrough]];
		case 4:
			parser = static_cast<JsonToNVSE::Parser>(eval.GetNthArg(3)->GetInt());
			if (parser >= JsonToNVSE::kParser_Invalid)
				return true;
			[[fallthrough]];
		case 3:
			jsonPointer = eval.GetNthArg(2)->GetString();
			break;
		case 2:
			break;
		default:
			throw std::logic_error("Invalid case for switch!");
		}

		auto [JSON_FullPath, relPath] = GetFullPath(std::move(json_path_rel));
		JsonToNVSE::NewJsonValueVariant_OrRef elemAsJSON = JsonToNVSE::GetJSONFromNVSE(elem, parser);

		//if jsonPointer is empty, then the entire file will be replaced; no point in reading it.
		bool const readFileAtJPointer = !jsonPointer.empty();
		if (readFileAtJPointer)
		{
			constexpr std::string_view funcName = { "WriteToJSONFile" };
			if (auto jsonValOpt = ReadJSONWithParser(parser, JSON_FullPath, relPath, funcName, cache, &eval))
			{
				JsonToNVSE::JsonValueVariant* jsonVal = std::get_if<JsonToNVSE::JsonValueVariant>(&jsonValOpt.value());
				bool jsonCached = false; // assume new value was created (uncached)
				if (jsonVal)	//true only if no caching is involved.
				{
					if (!saveFile)	//it's all for nothing if changes aren't being cached and won't be saved to file.
						return true;
					//The reason this isn't checked earlier, with "cached" and "savefile"...
					// ...is because the user might've cached the file earlier (which will be retrieved even if "cached" = false).
				}
				else
				{
					jsonVal = &std::get_if<JsonToNVSE::JsonValueVariantRef>(&jsonValOpt.value())->get();	//I hate myself
					jsonCached = true;
				}

				if (JsonToNVSE::InsertValueAtJSONPointer(*jsonVal, JsonToNVSE::GetRef(elemAsJSON), jsonPointer, funcName, &eval))
				{
					//Change elemAsJSON to point to the entire parsed file (which was modified).
					if (!jsonCached)
						elemAsJSON = std::move(*jsonVal);	//Move jsonVal if it's not owned by Map global
					else
					{
						elemAsJSON = std::ref(*jsonVal); //elemAsJSON points to global map value
						*result = true;	//success if cached data was modified
					}
				}
				else
					return true;
			}
			else //catch parsing errors
			{
				return true;
			}
		}

		if (saveFile)
		{

			const auto path = std::filesystem::path(JSON_FullPath);

			if (std::ofstream output(path, std::ios::binary);	//erase previous contents, potentially create new file.
				output.is_open())
			{
				std::visit([&output, compact](auto&& val) {
					if (compact) {
						output << val; // Compact
					}
					else {
						output << std::setw(4) << val; // Pretty-printed with 4-space indents.
					}
				}, JsonToNVSE::GetRef(elemAsJSON));
				*result = true;	//success if data was written to file
			}
		}

		if (!readFileAtJPointer && cache)
		{
			// File was either created, or was completely replaced; cache that new data.
			// Also possible that file didn't exist and wasn't created, but we can still cache that data.
			JsonToNVSE::kJSONMap.AddFile(relPath.data(), std::move(JsonToNVSE::GetRef(elemAsJSON)));
			*result = true;	//success if cached data is changed
		}
	}
	return true;
}

#pragma endregion

#pragma region INI

namespace IniToNVSE {

	namespace {

		template <class T>
		concept INIValue = std::integral<T> || std::floating_point<T> || std::convertible_to<T, const char*>;

		class CachedINIMap : public CachedFileMap<CSimpleIniA> {
		public:
			class FileEntry : public FileKey {
			public:
				FileEntry() noexcept {};
				FileEntry(const char* apRelativePath, const Script* apScript) noexcept {
					char cPath[MAX_PATH];
					char* pDot = nullptr;
					if (apRelativePath && apRelativePath[0]) {
						if (!CopyToBuffer(cPath, sizeof(cPath), apRelativePath, pDot)) {
							assert(false);
							return;
						}

						// Make string end with ".ini" if it didn't have a file extension.
						// Otherwise, unlike in JIP's GetINIPath, we accept extensions other than ".ini"
						if (!pDot)
							strcat_s(cPath, ".ini");

						strKey = cPath;
					}
					else if (apScript) {
						const ModInfo* pMod = apScript->GetFile(-1);
						if (!pMod) [[unlikely]]
							return;

						if (!CopyToBuffer(cPath, sizeof(cPath), pMod->name, pDot)) [[unlikely]] {
							assert(false);
							return;
						}

						assert(pDot);

						// Replace .esm/p ending with .ini
						if (pDot) [[likely]] {
							pDot[1] = 'i';
							pDot[2] = 'n';
							pDot[3] = 'i';
						}

						strKey = cPath;
					}
				};
				FileEntry(const FileEntry& arEntry) noexcept : FileKey(arEntry) {};
				FileEntry(FileKey&& arOther) noexcept : FileKey(std::move(arOther)) {};

				operator bool() const noexcept { return strKey; }

				template<uint32_t N>
				const char* __fastcall BuildFullPath(char (&acBuffer)[N]) const noexcept {
					strcpy_s(acBuffer, N, "data\\config\\");
					strcat_s(acBuffer, N, strKey.c_str());
					return acBuffer;
				}
			};

			class ValueEntry {
			public:
				ValueEntry() noexcept {};
				ValueEntry(const char* apRelativePath, const Script* apScript, const char* apSection, const char* apKey, const char* apComment = nullptr) noexcept
					: kFileEntry(apRelativePath, apScript), pSection(apSection), pKey(apKey), pComment(apComment) {}
				ValueEntry(const FileEntry& arEntry, const char* apSection, const char* apKey, const char* apComment = nullptr) noexcept
					: kFileEntry(arEntry), pSection(apSection), pKey(apKey), pComment(apComment) {}
				ValueEntry(const ValueEntry& arOther) noexcept 
					: kFileEntry(arOther.kFileEntry), pSection(arOther.pSection), pKey(arOther.pKey), pComment(arOther.pComment) {}
				ValueEntry(ValueEntry&& arOther) noexcept 
					: kFileEntry(std::move(arOther.kFileEntry)), pSection(arOther.pSection), pKey(arOther.pKey), pComment(arOther.pComment)
				{ arOther.pSection = nullptr; arOther.pKey = nullptr; arOther.pComment = nullptr; }

				FileEntry	kFileEntry;
				const char*	pSection	= nullptr;
				const char*	pKey		= nullptr;
				const char* pComment	= nullptr;

				operator bool() const noexcept { return kFileEntry.strKey; }
			};

		private:
			__declspec(noinline) CSimpleIniA* __fastcall OpenINI(const FileEntry& arKey, bool abCreate = false) noexcept {
				char cFullPath[MAX_PATH];
				CSimpleIniA kINI(true);
				const SI_Error eError = kINI.LoadFile(arKey.BuildFullPath(cFullPath));
				if (eError >= SI_OK || abCreate) [[likely]] {
					return &emplace(arKey.strKey, std::move(kINI)).first->second;
				}
				return nullptr;
			}

			__declspec(noinline) CSimpleIniA* __fastcall GetINI(const FileEntry& arKey, bool abCreate = false) noexcept {
				CSimpleIniA* pINI = FindFile(arKey);
				if (!pINI && arKey) {
					pINI = OpenINI(arKey, abCreate);
				}
				return pINI;
			}

		public:
			__declspec(noinline) SI_Error __fastcall SaveINI(const FileEntry& arKey) noexcept {
				std::scoped_lock kLock(*this);
				CSimpleIniA* pINI = FindFile(arKey);
				if (pINI) [[likely]] {
					char cFullPath[MAX_PATH];
					return pINI->SaveFile(arKey.BuildFullPath(cFullPath), false);
				}
				return SI_FAIL;
			}

			__declspec(noinline) SI_Error __fastcall ReloadINI(const FileEntry& arKey) noexcept {
				std::scoped_lock kLock(*this);
				CSimpleIniA* pINI = FindFile(arKey);
				if (pINI) [[likely]] {
					char cFullPath[MAX_PATH];
					return pINI->LoadFile(arKey.BuildFullPath(cFullPath));
				}
				return SI_FAIL;
			}

			__declspec(noinline) bool __fastcall HasValue(const ValueEntry& arEntry) noexcept {
				std::scoped_lock kLock(*this);
				CSimpleIniA* pINI = GetINI(arEntry.kFileEntry);
				if (pINI) [[likely]] {
					const char* pValue = pINI->GetValue(arEntry.pSection, arEntry.pKey);
					return pValue && pValue[0];
				}
				return false;
			}

			template<INIValue T>
			SI_Error __fastcall SetValue(const ValueEntry& arEntry, const T& aValue) noexcept {
				std::scoped_lock kLock(*this);
				CSimpleIniA* pINI = GetINI(arEntry.kFileEntry, true);
				if (pINI) [[likely]] {
					if constexpr (std::same_as<T, bool>)
						return pINI->SetBoolValue(arEntry.pSection, arEntry.pKey, aValue, arEntry.pComment);
					else if constexpr (std::integral<T>)
						return pINI->SetLongValue(arEntry.pSection, arEntry.pKey, aValue, arEntry.pComment);
					else if constexpr (std::floating_point<T>)
						return pINI->SetDoubleValue(arEntry.pSection, arEntry.pKey, aValue, arEntry.pComment);
					else if constexpr (std::convertible_to<T, const char*>)
						return pINI->SetValue(arEntry.pSection, arEntry.pKey, static_cast<const char*>(aValue), arEntry.pComment);
				}
				return SI_FILE;
			}

			template<INIValue T>
			SI_Error __fastcall GetValue(const ValueEntry& arEntry, T& aValue, const T& aDefault) noexcept {
				std::scoped_lock kLock(*this);
				const CSimpleIniA* pINI = GetINI(arEntry.kFileEntry);
				if (pINI) [[likely]] {
					if constexpr (std::same_as<T, bool>)
						aValue = pINI->GetBoolValue(arEntry.pSection, arEntry.pKey, aDefault);
					else if constexpr (std::integral<T>)
						aValue = pINI->SetLongValue(arEntry.pSection, arEntry.pKey, aDefault);
					else if constexpr (std::floating_point<T>)
						aValue = pINI->GetDoubleValue(arEntry.pSection, arEntry.pKey, aDefault);
					else if constexpr (std::convertible_to<T, const char*>)
						aValue = pINI->GetValue(arEntry.pSection, arEntry.pKey, static_cast<const char*>(aDefault));

					return SI_OK;
				}
				return SI_FILE;
			}

			template<INIValue T>
			T __fastcall GetValue(const ValueEntry& arEntry, const T& aDefault) noexcept {
				T tValue;
				if (GetValue(arEntry, tValue, aDefault) >= SI_OK)
					return tValue;
				return aDefault;
			}

			template<INIValue T>
			SI_Error __fastcall GetOrCreateValue(const ValueEntry& arEntry, T& aValue, const T& aDefault) noexcept {
				std::scoped_lock kLock(*this);
				CSimpleIniA* pINI = GetINI(arEntry.kFileEntry, true);
				if (pINI) [[likely]] {
					aValue = pINI->GetOrCreate(arEntry.pSection, arEntry.pKey, aDefault, arEntry.pComment);

					return SI_OK;
				}
				return SI_FILE;
			}

			template<INIValue T>
			T __fastcall GetOrCreateValue(const ValueEntry& arEntry, const T& aDefault) noexcept {
				T tValue;
				if (GetOrCreateValue(arEntry, tValue, aDefault) >= SI_OK)
					return tValue;
				return aDefault;
			}
	
		};

		using INIFileEntry = CachedINIMap::FileEntry;
	}

	static CachedINIMap kINIMap;
	
	// Returns section, key, fullPath.
	// relIniPath may be adjusted to point to defaultModPath_Out; it must not modify/outlive defaultModPath_Out.
	[[nodiscard]] static CachedINIMap::ValueEntry __fastcall BuildValueEntry(const Script* apScript, std::string& arSectionAndKey, const char* apRelativePath, const char* apComment = nullptr) noexcept {
		auto [rSection, rKey] = SplitStringBySingleDelimiter(arSectionAndKey, ":/\\");
		if (!rSection || !rKey)
			return {};

		return { apRelativePath, apScript, rSection, rKey, apComment };
	}

	using StringOrNumber = std::variant<const char*, double>;

	namespace SetINIValue {
		static SI_Error __fastcall Call(const Script* apScript, std::string& arSectionAndKey, StringOrNumber& arNewValue, const char* apRelativePath, const char* apComment = nullptr) noexcept {
			CachedINIMap::ValueEntry kEntry = BuildValueEntry(apScript, arSectionAndKey, apRelativePath, apComment);
			if (!kEntry)
				return SI_FAIL;

			if (const char** ppString = std::get_if<const char*>(&arNewValue)) {
				return kINIMap.SetValue(kEntry, *ppString);
			}
			else {
				return kINIMap.SetValue(kEntry, std::get<double>(arNewValue));
			}
		}
	}

	namespace SetINIInteger {
		static SI_Error __fastcall Call(const Script* apScript, std::string& arSectionAndKey, int32_t aiNewValue, const char* apRelativePath, const char* apComment = nullptr) noexcept {
			CachedINIMap::ValueEntry kEntry = BuildValueEntry(apScript, arSectionAndKey, apRelativePath);
			if (!kEntry)
				return SI_FAIL;

			return kINIMap.SetValue(kEntry, aiNewValue);
		}
	}

	namespace GetINIValue {
		static void __fastcall Call_GetOrDefault(const Script* apScript, std::string& arSectionAndKey, const char* apRelativePath, auto &result) noexcept {
			CachedINIMap::ValueEntry kEntry = BuildValueEntry(apScript, arSectionAndKey, apRelativePath);
			if (!kEntry)
				return;

			result = kINIMap.GetValue(kEntry, result);
		}

		static void __fastcall Call_GetOrCreate(const Script* apScript, std::string& arSectionAndKey, const char* apRelativePath, auto& result, const char* apComment = nullptr) noexcept {
			CachedINIMap::ValueEntry kEntry = BuildValueEntry(apScript, arSectionAndKey, apRelativePath);
			if (!kEntry)
				return;

			result = kINIMap.GetOrCreateValue(kEntry, result);
		}
	};

}

//Most code copied from JIP LN NVSE's GetINIString
bool Cmd_HasINISetting_Cached_Execute(COMMAND_ARGS) {
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		const char* pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(HasINISetting_Cached, eval, std::tie(strSectionAndKey), std::tie(pRelativePath));

		const IniToNVSE::CachedINIMap::ValueEntry kEntry = IniToNVSE::BuildValueEntry(scriptObj, strSectionAndKey, pRelativePath);
		if (kEntry)
			*result = IniToNVSE::kINIMap.HasValue(kEntry);
	}
	return true;
}

bool Cmd_SetINIValue_Cached_Execute(COMMAND_ARGS) {
	*result = SI_Error::SI_FAIL;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		IniToNVSE::StringOrNumber dValue;
		const char* pRelativePath = nullptr, * pComment = nullptr;
		EXTRACT_ALL_ARGS_EXP(SetINIValue_Cached, eval, std::tie(strSectionAndKey, dValue), std::tie(pRelativePath, pComment));

		*result = IniToNVSE::SetINIValue::Call(scriptObj, strSectionAndKey, dValue, pRelativePath, pComment);
	}
	return true;
}

bool Cmd_SetINIInteger_Cached_Execute(COMMAND_ARGS) {
	*result = SI_Error::SI_FAIL;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		int32_t iValue;
		const char* pRelativePath = nullptr, * pComment = nullptr;
		EXTRACT_ALL_ARGS_EXP(SetINIInteger_Cached, eval, std::tie(strSectionAndKey, iValue), std::tie(pRelativePath, pComment));

		*result = IniToNVSE::SetINIInteger::Call(scriptObj, strSectionAndKey, iValue, pRelativePath, pComment);
	}
	return true;
}

bool Cmd_GetINIFloatOrCreate_Cached_Execute(COMMAND_ARGS) {
	*result = 0;	//also the default creation value.
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		const char* pComment = nullptr, * pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(GetINIFloatOrCreate_Cached, eval, std::tie(strSectionAndKey), std::tie(pRelativePath, *result, pComment));

		IniToNVSE::GetINIValue::Call_GetOrCreate(scriptObj, strSectionAndKey, pRelativePath, *result, pComment);
	}
	return true;
}

bool Cmd_GetINIStringOrCreate_Cached_Execute(COMMAND_ARGS) {
	const char* pString = ""; //also the default creation value.
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		const char* pComment = nullptr, * pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(GetINIStringOrCreate_Cached, eval, std::tie(strSectionAndKey), std::tie(pRelativePath, pString, pComment));

		IniToNVSE::GetINIValue::Call_GetOrCreate(scriptObj, strSectionAndKey, pRelativePath, pString, pComment);
	}
	g_strInterface->Assign(PASS_COMMAND_ARGS, pString);
	return true;
}

bool Cmd_GetINIFloatOrDefault_Cached_Execute(COMMAND_ARGS) {
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		const char* pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(GetINIFloatOrDefault_Cached, eval, std::tie(strSectionAndKey), std::tie(pRelativePath, *result));

		IniToNVSE::GetINIValue::Call_GetOrDefault(scriptObj, strSectionAndKey, pRelativePath, *result);
	}
	return true;
}

bool Cmd_GetINIStringOrDefault_Cached_Execute(COMMAND_ARGS) {
	const char* pString = "";
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		std::string strSectionAndKey;
		const char* pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(GetINIStringOrDefault_Cached, eval, std::tie(strSectionAndKey), std::tie(pRelativePath, pString));

		IniToNVSE::GetINIValue::Call_GetOrDefault(scriptObj, strSectionAndKey, pRelativePath, pString);
	}
	g_strInterface->Assign(PASS_COMMAND_ARGS, pString);
	return true;
}

bool Cmd_SaveCachedIniFile_Execute(COMMAND_ARGS) {
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		const char* pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(SaveCachedIniFile, eval, g_NoArgs, std::tie(pRelativePath));

		const IniToNVSE::INIFileEntry kFileEntry(pRelativePath, scriptObj);
		if (kFileEntry)
			*result = IniToNVSE::kINIMap.SaveINI(kFileEntry) >= SI_OK;
	}
	return true;
}

bool Cmd_ReloadIniCache_Execute(COMMAND_ARGS) {
	*result = 0;
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		const char* pRelativePath = nullptr;
		EXTRACT_ALL_ARGS_EXP(SaveCachedIniFile, eval, g_NoArgs, std::tie(pRelativePath));

		const IniToNVSE::INIFileEntry kFileEntry(pRelativePath, scriptObj);
		if (kFileEntry)
			*result = IniToNVSE::kINIMap.ReloadINI(kFileEntry) >= SI_OK;
	}
	return true;
}

#pragma endregion

bool Cmd_ClearFileCacheShowOff_Execute(COMMAND_ARGS) {
	enum CacheToClear : uint8_t {
		kCache_Ini = 0,
		kCache_Json
	};

	*result = 0; //hasCleared
	if (PluginExpressionEvaluator eval(PASS_COMMAND_ARGS);
		eval.ExtractArgs())
	{
		// Relative to different folders, depending on toClearMode.
		// This is due to json/ini/etc funcs reading at different base folders, for consistency.
		const char* pRelativePath = nullptr;
		CacheToClear eClearMode;
		EXTRACT_ALL_ARGS_EXP(ClearFileCacheShowOff, eval, std::tie(pRelativePath, eClearMode), g_NoArgs);
		if (eClearMode == kCache_Ini) {
			const IniToNVSE::INIFileEntry kFileEntry(pRelativePath, scriptObj);
			if (kFileEntry) {
				*result = IniToNVSE::kINIMap.RemoveFile(kFileEntry);
			}
		}
		else if (eClearMode == kCache_Json) {
			if (pRelativePath && pRelativePath[0]) {
				*result = JsonToNVSE::kJSONMap.RemoveFile(pRelativePath);
			}
		}
	}
	return true;
}

#if _DEBUG
bool Cmd_DemoTestFile_Execute(COMMAND_ARGS)
{
	*result = 0;

	std::filesystem::path path = { "test" };

	auto i = tao::config::from_file(path);
	_MESSAGE("%i", static_cast<int>(i.type()));

	return true;
}
#endif