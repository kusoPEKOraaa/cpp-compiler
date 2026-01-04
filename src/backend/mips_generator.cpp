#include "../../include/backend/mips_generator.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace backend {
namespace {

std::string trim(const std::string& text) {
	std::size_t start = 0;
	while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) {
		++start;
	}
	std::size_t end = text.size();
	while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
		--end;
	}
	return text.substr(start, end - start);
}

std::string stripTrailingComma(const std::string& token) {
	std::string result = trim(token);
	if (!result.empty() && result.back() == ',') {
		result.pop_back();
	}
	return trim(result);
}

std::vector<std::string> splitTopLevelComma(const std::string& text) {
	std::vector<std::string> parts;
	std::string current;
	int depthBracket = 0;
	int depthParen = 0;
	for (char ch : text) {
		if (ch == '[') {
			++depthBracket;
		} else if (ch == ']') {
			--depthBracket;
		} else if (ch == '(') {
			++depthParen;
		} else if (ch == ')') {
			--depthParen;
		}
		if (ch == ',' && depthBracket == 0 && depthParen == 0) {
			parts.push_back(trim(current));
			current.clear();
		} else {
			current.push_back(ch);
		}
	}
	if (!current.empty()) {
		parts.push_back(trim(current));
	}
	return parts;
}

int stringToInt(const std::string& text) {
	try {
		std::size_t processed = 0;
		int value = std::stoi(text, &processed, 10);
		if (processed != text.size()) {
			return 0;
		}
		return value;
	} catch (...) {
		return 0;
	}
}

int alignTo(int value, int alignment) {
	if (alignment <= 0) {
		return value;
	}
	int remainder = value % alignment;
	if (remainder == 0) {
		return value;
	}
	return value + alignment - remainder;
}

bool isPowerOfTwo(int value) {
	return value > 0 && (value & (value - 1)) == 0;
}

int log2OfPowerOfTwo(int value) {
	int shift = 0;
	while (value > 1) {
		value >>= 1;
		++shift;
	}
	return shift;
}

bool fitsSigned16(int value) {
	return value >= -32768 && value <= 32767;
}

bool fitsUnsigned16(int value) {
	return value >= 0 && value <= 0xFFFF;
}

struct GlobalInt {
	std::string name;
	int value{0};
};

struct GlobalString {
	std::string name;
	std::vector<int> bytes;
};

struct GlobalArray {
	std::string name;
	std::vector<int> elems;
};

struct FunctionIR {
	std::string name;
	std::string returnType;
	std::vector<std::string> paramTypes;
	std::vector<std::string> paramNames;
	std::vector<std::string> bodyLines;
};

struct ModuleIR {
	std::vector<GlobalInt> globals;
	std::vector<GlobalString> strings;
	std::vector<GlobalArray> arrays;
	std::vector<FunctionIR> functions;
};

enum class OperandKind { SSA, Constant, Global, Null };

struct Operand {
	OperandKind kind{OperandKind::Null};
	std::string name;
	int constant{0};
};

struct TypedOperand {
	std::string type;
	Operand operand;
};

struct TypeDescriptor {
	int baseSize{4};
	std::vector<int> dimensions;
};

std::string stripLeadingAt(const std::string& name) {
	if (!name.empty() && name[0] == '@') {
		return name.substr(1);
	}
	return name;
}

std::string mangleSymbol(const std::string& rawName) {
	std::string name = stripLeadingAt(rawName);
	if (!name.empty() && name[0] == '.') {
		return name;
	}
	return "g_" + name;
}

Operand parseValue(const std::string& token) {
	std::string value = stripTrailingComma(token);
	if (value.empty()) {
		return Operand{OperandKind::Null, "", 0};
	}
	if (value == "null") {
		return Operand{OperandKind::Null, "", 0};
	}
	if (value == "true") {
		return Operand{OperandKind::Constant, "", 1};
	}
	if (value == "false") {
		return Operand{OperandKind::Constant, "", 0};
	}
	if (value[0] == '%') {
		return Operand{OperandKind::SSA, value, 0};
	}
	if (value[0] == '@') {
		return Operand{OperandKind::Global, value, 0};
	}
	return Operand{OperandKind::Constant, "", stringToInt(value)};
}

TypedOperand parseTypedOperand(const std::string& text) {
	std::string cleaned = trim(text);
	std::size_t pos = cleaned.find_last_of(' ');
	if (pos == std::string::npos) {
		return TypedOperand{cleaned, Operand{OperandKind::Null, "", 0}};
	}
	std::string type = trim(cleaned.substr(0, pos));
	std::string value = cleaned.substr(pos + 1);
	return TypedOperand{type, parseValue(value)};
}

TypeDescriptor parseTypeDescriptor(const std::string& rawType) {
	std::string text;
	text.reserve(rawType.size());
	for (char ch : rawType) {
		if (!std::isspace(static_cast<unsigned char>(ch))) {
			text.push_back(ch);
		}
	}
	TypeDescriptor descriptor;
	std::string current = text;
	while (!current.empty() && current.front() == '[') {
		std::size_t xPos = current.find('x');
		if (xPos == std::string::npos) {
			break;
		}
		int count = stringToInt(current.substr(1, xPos - 1));
		descriptor.dimensions.push_back(count);
		int depth = 1;
		std::size_t pos = xPos + 1;
		while (pos < current.size() && depth > 0) {
			if (current[pos] == '[') {
				++depth;
			} else if (current[pos] == ']') {
				--depth;
			}
			++pos;
		}
		if (pos == 0) {
			break;
		}
		if (pos <= current.size()) {
			current = current.substr(xPos + 1, pos - xPos - 2);
			if (!current.empty() && current.front() == '[') {
				continue;
			}
			break;
		} else {
			break;
		}
	}
	if (current.empty()) {
		descriptor.baseSize = 4;
	} else if (current.rfind("i8", 0) == 0) {
		descriptor.baseSize = 1;
	} else if (current.rfind("i32", 0) == 0) {
		descriptor.baseSize = 4;
	} else {
		descriptor.baseSize = 4;
	}
	return descriptor;
}

std::vector<int> parseStringBytes(const std::string& literal) {
	std::vector<int> bytes;
	for (std::size_t i = 0; i < literal.size(); ++i) {
		char ch = literal[i];
		if (ch == '\\' && i + 2 < literal.size()) {
			char hi = literal[i + 1];
			char lo = literal[i + 2];
			auto hexDigit = [](char c) -> int {
				if (c >= '0' && c <= '9') {
					return c - '0';
				}
				if (c >= 'A' && c <= 'F') {
					return 10 + (c - 'A');
				}
				if (c >= 'a' && c <= 'f') {
					return 10 + (c - 'a');
				}
				return 0;
			};
			int value = (hexDigit(hi) << 4) | hexDigit(lo);
			bytes.push_back(value & 0xFF);
			i += 2;
		} else {
			bytes.push_back(static_cast<unsigned char>(ch));
		}
	}
	return bytes;
}

class IRParser {
public:
	explicit IRParser(ModuleIR& module) : module_(module) {}

	void parse(const std::string& filename) {
		std::ifstream input(filename);
		if (!input.is_open()) {
			throw std::runtime_error("failed to open LLVM IR file: " + filename);
		}
		std::string line;
		while (std::getline(input, line)) {
			std::string stripped = trim(line);
			if (stripped.empty() || stripped[0] == ';') {
				continue;
			}
			if (stripped.rfind("declare", 0) == 0) {
				continue;
			}
			if (stripped[0] == '@') {
				parseGlobal(stripped);
				continue;
			}
			if (stripped.rfind("define", 0) == 0) {
				parseFunction(stripped, input);
			}
		}
	}

private:
	void parseGlobal(const std::string& line) {
		std::size_t eqPos = line.find('=');
		if (eqPos == std::string::npos) {
			return;
		}
		std::string name = trim(line.substr(0, eqPos));
		std::string rhs = trim(line.substr(eqPos + 1));
		if (!name.empty() && name[0] == '@') {
			name = name.substr(1);
		}
		// string constant
		if (rhs.find("constant") != std::string::npos && rhs.find("c\"") != std::string::npos) {
			std::size_t literalPos = rhs.find("c\"");
			std::size_t endPos = rhs.rfind('"');
			if (literalPos == std::string::npos || endPos == std::string::npos || endPos <= literalPos + 2) {
				return;
			}
			std::string literal = rhs.substr(literalPos + 2, endPos - literalPos - 2);
			module_.strings.push_back(GlobalString{name, parseStringBytes(literal)});
			return;
		}

		// array initializer like: [N x i32] [i32 1, i32 2] or zeroinitializer
		std::size_t arrOpen = rhs.find('[');
		if (arrOpen != std::string::npos) {
			// look for pattern: [<n> x i32]
			std::size_t xPos = rhs.find('x', arrOpen);
			std::size_t rbr = rhs.find(']', arrOpen);
			if (xPos != std::string::npos && rbr != std::string::npos && xPos < rbr) {
				int count = stringToInt(trim(rhs.substr(arrOpen + 1, xPos - arrOpen - 1)));
				// now check if initializer list exists
				std::size_t initPos = rhs.find('[', rbr + 1);
				if (initPos == std::string::npos) {
					// maybe 'zeroinitializer'
					if (rhs.find("zeroinitializer") != std::string::npos) {
						GlobalArray arr{name, std::vector<int>(count, 0)};
						module_.arrays.push_back(std::move(arr));
						return;
					}
				} else {
					// parse 'i32' initializers inside brackets
					std::size_t initEnd = rhs.find(']', initPos + 1);
					if (initEnd == std::string::npos) {
						initEnd = rhs.size();
					}
					std::string list = rhs.substr(initPos + 1, initEnd - initPos - 1);
					std::vector<int> elems;
					// find occurrences of 'i32' followed by number
					std::size_t pos = 0;
					while (true) {
						std::size_t i32pos = list.find("i32", pos);
						if (i32pos == std::string::npos) break;
						std::size_t numStart = i32pos + 3;
						// skip spaces
						while (numStart < list.size() && std::isspace((unsigned char)list[numStart])) ++numStart;
						std::size_t numEnd = numStart;
						// allow negative sign
						if (numEnd < list.size() && (list[numEnd] == '+' || list[numEnd] == '-')) ++numEnd;
						while (numEnd < list.size() && (std::isdigit((unsigned char)list[numEnd]) )) ++numEnd;
						std::string numText = list.substr(numStart, numEnd - numStart);
						elems.push_back(stringToInt(numText));
						pos = numEnd;
					}
					// pad with zeros if fewer than count
					if (static_cast<int>(elems.size()) < count) {
						elems.resize(count, 0);
					}
					GlobalArray arr{name, elems};
					module_.arrays.push_back(std::move(arr));
					return;
				}
			}
		}

		// fallback: simple scalar i32 global
		std::size_t i32Pos = rhs.find("i32");
		if (i32Pos != std::string::npos) {
			std::string valueText = trim(rhs.substr(i32Pos + 3));
			module_.globals.push_back(GlobalInt{name, stringToInt(valueText)});
			return;
		}
	}

	void parseFunction(const std::string& header, std::ifstream& input) {
		FunctionIR function;
		std::size_t nameStart = header.find('@');
		std::size_t paramsStart = header.find('(', nameStart);
		if (nameStart == std::string::npos || paramsStart == std::string::npos) {
			return;
		}
		std::string returnType = trim(header.substr(6, nameStart - 6));
		std::string name = header.substr(nameStart + 1, paramsStart - nameStart - 1);
		std::size_t paramsEnd = header.find(')', paramsStart);
		std::string params = paramsEnd == std::string::npos ? "" : header.substr(paramsStart + 1, paramsEnd - paramsStart - 1);
		function.name = name;
		function.returnType = trim(returnType);

		auto paramList = splitTopLevelComma(params);
		for (const auto& param : paramList) {
			if (param.empty()) {
				continue;
			}
			TypedOperand operand = parseTypedOperand(param);
			function.paramTypes.push_back(operand.type);
			function.paramNames.push_back(operand.operand.name.empty() ? operand.type : operand.operand.name);
		}

		std::string line;
		while (std::getline(input, line)) {
			std::string stripped = trim(line);
			if (stripped == "}") {
				break;
			}
			if (!stripped.empty()) {
				function.bodyLines.push_back(stripped);
			}
		}
		module_.functions.push_back(std::move(function));
	}

	ModuleIR& module_;
};

class FunctionGenerator {
public:
	FunctionGenerator(const FunctionIR& function, const OptimizationOptions& options, std::vector<std::string>& sink)
		: fn_(function), options_(options), sink_(sink) {
		for (std::size_t i = 0; i < fn_.paramNames.size(); ++i) {
			paramOffsets_[fn_.paramNames[i]] = static_cast<int>(i) * 4;
		}
		for (const auto& line : fn_.bodyLines) {
			if (!line.empty() && line.back() == ':') {
				std::string label = line.substr(0, line.size() - 1);
				labelNames_[label] = fn_.name + "_" + label;
			}
		}

		collectPhiMoves();
		countUses();
	}

	void generate() {
		exitLabel_ = fn_.name + "__exit";
		for (const auto& line : fn_.bodyLines) {
			if (line.empty()) {
				continue;
			}
			if (line.back() == ':') {
				emitLabel(line.substr(0, line.size() - 1));
			} else {
				processInstruction(line);
			}
		}
		emit(exitLabel_ + ":");

		int totalSlots = static_cast<int>(slotCount_) + 2;
		int rawSize = totalSlots * 4;
		if (rawSize < 16) {
			rawSize = 16;
		}
		frameSize_ = alignTo(rawSize, 16);

		writePrologue();
		for (const auto& line : body_) {
			sink_.push_back(line);
		}
		writeEpilogue();
		sink_.push_back("");
	}

private:
	void emit(const std::string& line) {
		body_.push_back(line);
	}

	std::string memRef(int offset) const {
		return std::to_string(offset) + "($fp)";
	}

	int assignSlot(const std::string& name) {
		auto it = valueOffsets_.find(name);
		if (it != valueOffsets_.end()) {
			return it->second;
		}
		int offset = -12 - static_cast<int>(slotCount_) * 4;
		valueOffsets_[name] = offset;
		++slotCount_;
		return offset;
	}

	int allocateStackSpace(int sizeBytes) {
		int words = (sizeBytes + 3) / 4;
		if (words <= 0) {
			words = 1;
		}
		std::size_t wordCount = static_cast<std::size_t>(words);
		int offset = -12 - static_cast<int>((slotCount_ + wordCount - 1) * 4);
		slotCount_ += wordCount;
		return offset;
	}

	int computeAllocaSize(const std::string& typeText) const {
		std::string text = trim(typeText);
		if (text.empty()) {
			return 4;
		}
		int totalElements = 1;
		for (std::size_t pos = 0; pos < text.size(); ++pos) {
			if (text[pos] == '[') {
				++pos;
				while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
					++pos;
				}
				std::size_t start = pos;
				while (pos < text.size() && (std::isdigit(static_cast<unsigned char>(text[pos])) || text[pos] == '+' || text[pos] == '-')) {
					++pos;
				}
				if (pos > start) {
					totalElements *= stringToInt(text.substr(start, pos - start));
				}
			}
		}
		int baseSize = 4;
		if (text.find("i8") != std::string::npos || text.find("i1") != std::string::npos) {
			baseSize = 1;
		}
		if (totalElements <= 0) {
			totalElements = 1;
		}
		return totalElements * baseSize;
	}

	void addUse(const Operand& op) {
		if (op.kind == OperandKind::SSA) {
			++useCount_[op.name];
		}
	}

	void dropUse(const Operand& op) {
		if (op.kind != OperandKind::SSA) {
			return;
		}
		auto it = useCount_.find(op.name);
		if (it == useCount_.end()) {
			return;
		}
		if (--(it->second) == 0) {
			useCount_.erase(it);
		}
	}

	bool isUnusedResult(const std::string&) const {
		return false;
	}

	void countUses() {
		auto handleBinary = [&](const std::string& rest) {
			std::string trimmed = trim(rest);
			std::size_t spacePos = trimmed.find(' ');
			std::string operandsText = spacePos == std::string::npos ? trimmed : trim(trimmed.substr(spacePos + 1));
			auto operands = splitTopLevelComma(operandsText);
			if (operands.size() == 2) {
				addUse(parseValue(operands[0]));
				addUse(parseValue(operands[1]));
			}
		};

		auto handleCallUses = [&](const std::string& text) {
			std::size_t argsStart = text.find('(');
			std::size_t argsEnd = text.rfind(')');
			if (argsStart == std::string::npos || argsEnd == std::string::npos || argsEnd <= argsStart) {
				return;
			}
			std::string argsText = text.substr(argsStart + 1, argsEnd - argsStart - 1);
			auto args = splitTopLevelComma(argsText);
			for (const auto& arg : args) {
				if (!trim(arg).empty()) {
					addUse(parseTypedOperand(arg).operand);
				}
			}
		};

		std::string currentLabel = "entry";
		for (const auto& line : fn_.bodyLines) {
			if (line.empty()) {
				continue;
			}
			if (line.back() == ':') {
				currentLabel = line.substr(0, line.size() - 1);
				continue;
			}

			std::string trimmed = trim(line);
			if (trimmed.rfind("store", 0) == 0) {
				auto parts = splitTopLevelComma(trim(trimmed.substr(5)));
				if (parts.size() == 2) {
					addUse(parseTypedOperand(parts[0]).operand);
					addUse(parseTypedOperand(parts[1]).operand);
				}
				continue;
			}
			if (trimmed.rfind("br", 0) == 0) {
				std::string rest = trim(trimmed.substr(2));
				if (rest.rfind("label", 0) != 0) {
					auto parts = splitTopLevelComma(rest);
					if (!parts.empty()) {
						addUse(parseTypedOperand(parts[0]).operand);
					}
				}
				continue;
			}
			if (trimmed.rfind("ret", 0) == 0) {
				std::string rest = trim(trimmed.substr(3));
				if (rest != "void" && !rest.empty()) {
					addUse(parseTypedOperand(rest).operand);
				}
				continue;
			}
			if (trimmed.rfind("call", 0) == 0 && trimmed.find('=') == std::string::npos) {
				handleCallUses(trimmed.substr(4));
				continue;
			}

			std::size_t eqPos = trimmed.find('=');
			if (eqPos == std::string::npos) {
				continue;
			}
			std::string rest = trim(trimmed.substr(eqPos + 1));
			if (rest.rfind("load", 0) == 0) {
				auto parts = splitTopLevelComma(rest.substr(4));
				if (parts.size() >= 2) {
					addUse(parseTypedOperand(parts[1]).operand);
				}
				continue;
			}
			if (rest.rfind("add", 0) == 0 || rest.rfind("sub", 0) == 0 || rest.rfind("mul", 0) == 0) {
				handleBinary(rest.substr(3));
				continue;
			}
			if (rest.rfind("sdiv", 0) == 0 || rest.rfind("srem", 0) == 0) {
				handleBinary(rest.substr(4));
				continue;
			}
			if (rest.rfind("xor", 0) == 0) {
				handleBinary(rest.substr(3));
				continue;
			}
			if (rest.rfind("icmp", 0) == 0) {
				handleBinary(rest.substr(4));
				continue;
			}
			if (rest.rfind("call", 0) == 0) {
				handleCallUses(rest.substr(4));
				continue;
			}
			if (rest.rfind("getelementptr", 0) == 0) {
				std::string gepRest = trim(rest.substr(13));
				if (gepRest.rfind("inbounds", 0) == 0) {
					gepRest = trim(gepRest.substr(8));
				}
				auto parts = splitTopLevelComma(gepRest);
				if (parts.size() >= 2) {
					addUse(parseTypedOperand(parts[1]).operand);
					for (std::size_t i = 2; i < parts.size(); ++i) {
						addUse(parseTypedOperand(parts[i]).operand);
					}
				}
				continue;
			}
			if (rest.rfind("phi", 0) == 0) {
				std::size_t pos = 0;
				while (true) {
					std::size_t lbr = rest.find('[', pos);
					if (lbr == std::string::npos) {
						break;
					}
					std::size_t rbr = rest.find(']', lbr);
					if (rbr == std::string::npos) {
						break;
					}
					std::string pairText = trim(rest.substr(lbr + 1, rbr - lbr - 1));
					auto parts = splitTopLevelComma(pairText);
					if (parts.size() == 2) {
						addUse(parseValue(parts[0]));
					}
					pos = rbr + 1;
				}
				continue;
			}
		}
	}

	struct PhiAssignment {
		std::string sourceLabel;
		std::string resultName;
		Operand value;
	};

	void collectPhiMoves() {
		std::string current = "entry";
		for (const auto& line : fn_.bodyLines) {
			if (line.empty()) {
				continue;
			}
			if (line.back() == ':') {
				current = line.substr(0, line.size() - 1);
				continue;
			}
			std::size_t eqPos = line.find('=');
			if (eqPos == std::string::npos) {
				continue;
			}
			std::string result = trim(line.substr(0, eqPos));
			std::string rest = trim(line.substr(eqPos + 1));
			if (rest.rfind("phi", 0) != 0) {
				continue;
			}
			assignSlot(result);
			std::size_t pos = 0;
			while (true) {
				std::size_t lbr = rest.find('[', pos);
				if (lbr == std::string::npos) {
					break;
				}
				std::size_t rbr = rest.find(']', lbr);
				if (rbr == std::string::npos) {
					break;
				}
				std::string pairText = trim(rest.substr(lbr + 1, rbr - lbr - 1));
				auto parts = splitTopLevelComma(pairText);
				if (parts.size() == 2) {
					Operand value = parseValue(parts[0]);
					std::string labelToken = trim(parts[1]);
					std::size_t percent = labelToken.find('%');
					std::string source = percent == std::string::npos ? labelToken : labelToken.substr(percent + 1);
					phiIncoming_[current].push_back(PhiAssignment{source, result, value});
				}
				pos = rbr + 1;
			}
		}
	}

	void emitPhiMovesForEdge(const std::string& sourceLabel, const std::string& destLabel) {
		auto it = phiIncoming_.find(destLabel);
		if (it == phiIncoming_.end()) {
			return;
		}
		for (const auto& phi : it->second) {
			if (phi.sourceLabel != sourceLabel) {
				continue;
			}
			loadValue(phi.value, "$t0");
			int slot = assignSlot(phi.resultName);
			emit("    sw $t0, " + memRef(slot));
		}
	}

	std::string nextStubLabel(const std::string& base) {
		return fn_.name + "_" + base + "_" + std::to_string(tempLabelCounter_++);
	}

	bool tryFoldSimpleBinary(const std::string& op, const Operand& lhs, const Operand& rhs, int& out) const {
		if (lhs.kind != OperandKind::Constant || rhs.kind != OperandKind::Constant) {
			return false;
		}
		if (op == "add") {
			out = lhs.constant + rhs.constant;
			return true;
		}
		if (op == "sub") {
			out = lhs.constant - rhs.constant;
			return true;
		}
		if (op == "mul") {
			out = lhs.constant * rhs.constant;
			return true;
		}
		return false;
	}

	bool tryFoldDivRem(const std::string& op, const Operand& lhs, const Operand& rhs, int& out) const {
		if (lhs.kind != OperandKind::Constant || rhs.kind != OperandKind::Constant) {
			return false;
		}
		if (rhs.constant == 0) {
			return false;
		}
		if (op == "sdiv") {
			out = lhs.constant / rhs.constant;
			return true;
		}
		if (op == "srem") {
			out = lhs.constant % rhs.constant;
			return true;
		}
		return false;
	}

	bool tryFoldICmp(const std::string& cond, const Operand& lhs, const Operand& rhs, int& out) const {
		if (lhs.kind != OperandKind::Constant || rhs.kind != OperandKind::Constant) {
			return false;
		}
		int l = lhs.constant;
		int r = rhs.constant;
		if (cond == "slt") {
			out = l < r;
			return true;
		}
		if (cond == "sgt") {
			out = l > r;
			return true;
		}
		if (cond == "sle") {
			out = l <= r;
			return true;
		}
		if (cond == "sge") {
			out = l >= r;
			return true;
		}
		if (cond == "eq") {
			out = l == r;
			return true;
		}
		if (cond == "ne") {
			out = l != r;
			return true;
		}
		return false;
	}

	std::string labelName(const std::string& llvmLabel) {
		auto it = labelNames_.find(llvmLabel);
		if (it != labelNames_.end()) {
			return it->second;
		}
		std::string mapped = fn_.name + "_" + llvmLabel;
		labelNames_[llvmLabel] = mapped;
		return mapped;
	}

	void emitLabel(const std::string& llvmLabel) {
		currentLabel_ = llvmLabel;
		cmpPending_.valid = false;
		emit(labelName(llvmLabel) + ":");
	}

	void writePrologue() {
		sink_.push_back(fn_.name + ":");
		sink_.push_back("    addiu $sp, $sp, -" + std::to_string(frameSize_));
		sink_.push_back("    sw $ra, " + std::to_string(frameSize_ - 4) + "($sp)");
		sink_.push_back("    sw $fp, " + std::to_string(frameSize_ - 8) + "($sp)");
		sink_.push_back("    addiu $fp, $sp, " + std::to_string(frameSize_));
	}

	void writeEpilogue() {
		sink_.push_back("    lw $ra, -4($fp)");
		sink_.push_back("    lw $fp, -8($fp)");
		sink_.push_back("    addiu $sp, $sp, " + std::to_string(frameSize_));
		sink_.push_back("    jr $ra");
		sink_.push_back("    nop");
	}

	void processInstruction(const std::string& line) {
		bool preserveCmp = line.rfind("br", 0) == 0;
		if (!preserveCmp) {
			cmpPending_.valid = false;
		}

		if (line.rfind("store", 0) == 0) {
			handleStore(line.substr(5));
			return;
		}
		if (line.rfind("br", 0) == 0) {
			handleBranch(line.substr(2));
			return;
		}
		if (line.rfind("ret", 0) == 0) {
			handleReturn(line.substr(3));
			return;
		}
		if (line.rfind("call", 0) == 0) {
			handleCall({}, line.substr(4), false);
			return;
		}

		std::size_t eqPos = line.find('=');
		if (eqPos == std::string::npos) {
			return;
		}
		std::string result = trim(line.substr(0, eqPos));
		std::string rest = trim(line.substr(eqPos + 1));
		if (rest.rfind("alloca", 0) == 0) {
			handleAlloca(result, rest.substr(6));
		} else if (rest.rfind("load", 0) == 0) {
			handleLoad(result, rest.substr(4));
		} else if (rest.rfind("phi", 0) == 0) {
			return;
		} else if (rest.rfind("add", 0) == 0) {
			handleBinaryOp(result, rest.substr(3), "add");
		} else if (rest.rfind("sub", 0) == 0) {
			handleBinaryOp(result, rest.substr(3), "sub");
		} else if (rest.rfind("mul", 0) == 0) {
			handleBinaryOp(result, rest.substr(3), "mul");
		} else if (rest.rfind("sdiv", 0) == 0) {
			handleSDiv(result, rest.substr(4));
		} else if (rest.rfind("srem", 0) == 0) {
			handleSRem(result, rest.substr(4));
		} else if (rest.rfind("xor", 0) == 0) {
			handleXor(result, rest.substr(3));
		} else if (rest.rfind("icmp", 0) == 0) {
			handleICmp(result, rest.substr(4));
		} else if (rest.rfind("call", 0) == 0) {
			handleCall(result, rest.substr(4), true);
		} else if (rest.rfind("getelementptr", 0) == 0) {
			handleGetElementPtr(result, rest.substr(13));
		}
	}

	void handleAlloca(const std::string& result, const std::string& rest) {
		std::string trimmed = trim(rest);
		auto parts = splitTopLevelComma(trimmed);
		std::string typeText = parts.empty() ? trimmed : trim(parts.front());
		int sizeBytes = computeAllocaSize(typeText);
		if (isUnusedResult(result)) {
			return;
		}
		int ptrSlot = assignSlot(result);
		int baseOffset = allocateStackSpace(sizeBytes);
		emit("    addiu $t0, $fp, " + std::to_string(baseOffset));
		emit("    sw $t0, " + memRef(ptrSlot));
	}

	void handleStore(const std::string& rest) {
		auto parts = splitTopLevelComma(rest);
		if (parts.size() != 2) {
			return;
		}
		TypedOperand value = parseTypedOperand(parts[0]);
		TypedOperand pointer = parseTypedOperand(parts[1]);

		loadValue(value.operand, "$t0");
		loadPointer(pointer, "$t1");
		emit("    sw $t0, 0($t1)");
	}

	void handleLoad(const std::string& result, const std::string& rest) {
		auto parts = splitTopLevelComma(rest);
		if (parts.size() < 2) {
			return;
		}
		TypedOperand pointer = parseTypedOperand(parts[1]);
		if (isUnusedResult(result)) {
			dropUse(pointer.operand);
			return;
		}
		loadPointer(pointer, "$t0");
		emit("    lw $t1, 0($t0)");
		int slot = assignSlot(result);
		emit("    sw $t1, " + memRef(slot));
	}

	void handleBinaryOp(const std::string& result, const std::string& rest, const std::string& op) {
		std::string trimmed = trim(rest);
		std::size_t spacePos = trimmed.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string operandsText = trim(trimmed.substr(spacePos + 1));
		auto operands = splitTopLevelComma(operandsText);
		if (operands.size() != 2) {
			return;
		}
		Operand lhs = parseValue(operands[0]);
		Operand rhs = parseValue(operands[1]);
		if (isUnusedResult(result)) {
			dropUse(lhs);
			dropUse(rhs);
			return;
		}
		int foldedValue = 0;
		if (options_.enableConstantFolding && tryFoldSimpleBinary(op, lhs, rhs, foldedValue)) {
			dropUse(lhs);
			dropUse(rhs);
			int slot = assignSlot(result);
			emit("    li $t2, " + std::to_string(foldedValue));
			emit("    sw $t2, " + memRef(slot));
			return;
		}

		// Use immediate arithmetic when a single constant fits in 16 bits.
		if (op == "add") {
			if (lhs.kind == OperandKind::Constant && fitsSigned16(lhs.constant) && rhs.kind != OperandKind::Constant) {
				int slot = assignSlot(result);
				loadValue(rhs, "$t0");
				emit("    addiu $t2, $t0, " + std::to_string(lhs.constant));
				emit("    sw $t2, " + memRef(slot));
				return;
			}
			if (rhs.kind == OperandKind::Constant && fitsSigned16(rhs.constant) && lhs.kind != OperandKind::Constant) {
				int slot = assignSlot(result);
				loadValue(lhs, "$t0");
				emit("    addiu $t2, $t0, " + std::to_string(rhs.constant));
				emit("    sw $t2, " + memRef(slot));
				return;
			}
		}

		if (op == "sub") {
			if (rhs.kind == OperandKind::Constant && fitsSigned16(-rhs.constant) && lhs.kind != OperandKind::Constant) {
				int slot = assignSlot(result);
				loadValue(lhs, "$t0");
				emit("    addiu $t2, $t0, " + std::to_string(-rhs.constant));
				emit("    sw $t2, " + memRef(slot));
				return;
			}
		}

		if (op == "xor") {
			if (lhs.kind == OperandKind::Constant && fitsUnsigned16(lhs.constant) && rhs.kind != OperandKind::Constant) {
				int slot = assignSlot(result);
				loadValue(rhs, "$t0");
				emit("    xori $t2, $t0, " + std::to_string(lhs.constant));
				emit("    sw $t2, " + memRef(slot));
				return;
			}
			if (rhs.kind == OperandKind::Constant && fitsUnsigned16(rhs.constant) && lhs.kind != OperandKind::Constant) {
				int slot = assignSlot(result);
				loadValue(lhs, "$t0");
				emit("    xori $t2, $t0, " + std::to_string(rhs.constant));
				emit("    sw $t2, " + memRef(slot));
				return;
			}
		}

		if (op == "mul" && options_.enableStrengthReduction) {
			const Operand* constOp = nullptr;
			const Operand* varOp = nullptr;
			if (lhs.kind == OperandKind::Constant && rhs.kind != OperandKind::Constant) {
				constOp = &lhs;
				varOp = &rhs;
			} else if (rhs.kind == OperandKind::Constant && lhs.kind != OperandKind::Constant) {
				constOp = &rhs;
				varOp = &lhs;
			}
			if (constOp && varOp) {
				int c = constOp->constant;
				if (c == 0) {
					int slot = assignSlot(result);
					emit("    sw $zero, " + memRef(slot));
					return;
				}
				if (c == 1) {
					int slot = assignSlot(result);
					loadValue(*varOp, "$t2");
					emit("    sw $t2, " + memRef(slot));
					return;
				}
				if (c > 0 && isPowerOfTwo(c)) {
					int shift = log2OfPowerOfTwo(c);
					loadValue(*varOp, "$t0");
					emit("    sll $t2, $t0, " + std::to_string(shift));
					int slot = assignSlot(result);
					emit("    sw $t2, " + memRef(slot));
					return;
				}
			}
		}

		loadValue(lhs, "$t0");
		loadValue(rhs, "$t1");
		if (op == "add") {
			emit("    addu $t2, $t0, $t1");
		} else if (op == "sub") {
			emit("    subu $t2, $t0, $t1");
		} else if (op == "mul") {
			emit("    mul $t2, $t0, $t1");
		}
		int slot = assignSlot(result);
		emit("    sw $t2, " + memRef(slot));
	}

	void handleSRem(const std::string& result, const std::string& rest) {
		std::string trimmed = trim(rest);
		std::size_t spacePos = trimmed.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string operandsText = trim(trimmed.substr(spacePos + 1));
		auto operands = splitTopLevelComma(operandsText);
		if (operands.size() != 2) {
			return;
		}
		Operand lhs = parseValue(operands[0]);
		Operand rhs = parseValue(operands[1]);
		if (isUnusedResult(result)) {
			dropUse(lhs);
			dropUse(rhs);
			return;
		}
		int foldedValue = 0;
		if (options_.enableConstantFolding && tryFoldDivRem("srem", lhs, rhs, foldedValue)) {
			dropUse(lhs);
			dropUse(rhs);
			int slot = assignSlot(result);
			emit("    li $t2, " + std::to_string(foldedValue));
			emit("    sw $t2, " + memRef(slot));
			return;
		}

		// srem by positive power-of-two: use quotient by shift to avoid div.
		if (rhs.kind == OperandKind::Constant && rhs.constant > 0 && isPowerOfTwo(rhs.constant)) {
			int shift = log2OfPowerOfTwo(rhs.constant);
			int slot = assignSlot(result);
			loadValue(lhs, "$t0");
			// quotient = (lhs + bias) >> shift, bias fixes negative rounding toward zero.
			emit("    sra $t1, $t0, 31");
			emit("    li $t3, " + std::to_string(rhs.constant - 1));
			emit("    and $t1, $t1, $t3");
			emit("    addu $t1, $t0, $t1");
			emit("    sra $t2, $t1, " + std::to_string(shift));
			// remainder = lhs - quotient * divisor (divisor is power-of-two => shift)
			emit("    sll $t3, $t2, " + std::to_string(shift));
			emit("    subu $t2, $t0, $t3");
			emit("    sw $t2, " + memRef(slot));
			return;
		}
		loadValue(lhs, "$t0");
		loadValue(rhs, "$t1");
		emit("    div $t0, $t1");
		emit("    mfhi $t2");
		int slot = assignSlot(result);
		emit("    sw $t2, " + memRef(slot));
	}

	void handleSDiv(const std::string& result, const std::string& rest) {
		std::string trimmed = trim(rest);
		std::size_t spacePos = trimmed.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string operandsText = trim(trimmed.substr(spacePos + 1));
		auto operands = splitTopLevelComma(operandsText);
		if (operands.size() != 2) {
			return;
		}
		Operand lhs = parseValue(operands[0]);
		Operand rhs = parseValue(operands[1]);
		if (isUnusedResult(result)) {
			dropUse(lhs);
			dropUse(rhs);
			return;
		}
		int foldedValue = 0;
		if (options_.enableConstantFolding && tryFoldDivRem("sdiv", lhs, rhs, foldedValue)) {
			dropUse(lhs);
			dropUse(rhs);
			int slot = assignSlot(result);
			emit("    li $t2, " + std::to_string(foldedValue));
			emit("    sw $t2, " + memRef(slot));
			return;
		}

		// sdiv by positive power-of-two: use arithmetic shift with bias for rounding toward zero.
		if (rhs.kind == OperandKind::Constant && rhs.constant > 0 && isPowerOfTwo(rhs.constant)) {
			int shift = log2OfPowerOfTwo(rhs.constant);
			int slot = assignSlot(result);
			loadValue(lhs, "$t0");
			emit("    sra $t1, $t0, 31");
			emit("    li $t3, " + std::to_string(rhs.constant - 1));
			emit("    and $t1, $t1, $t3");
			emit("    addu $t1, $t0, $t1");
			emit("    sra $t2, $t1, " + std::to_string(shift));
			emit("    sw $t2, " + memRef(slot));
			return;
		}
		loadValue(lhs, "$t0");
		loadValue(rhs, "$t1");
		emit("    div $t0, $t1");
		emit("    mflo $t2");
		int slot = assignSlot(result);
		emit("    sw $t2, " + memRef(slot));
	}

	void handleXor(const std::string& result, const std::string& rest) {
		std::string trimmed = trim(rest);
		std::size_t spacePos = trimmed.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string operandsText = trim(trimmed.substr(spacePos + 1));
		auto operands = splitTopLevelComma(operandsText);
		if (operands.size() != 2) {
			return;
		}
		Operand lhs = parseValue(operands[0]);
		Operand rhs = parseValue(operands[1]);
		if (isUnusedResult(result)) {
			dropUse(lhs);
			dropUse(rhs);
			return;
		}
		if (options_.enableConstantFolding && lhs.kind == OperandKind::Constant && rhs.kind == OperandKind::Constant) {
			dropUse(lhs);
			dropUse(rhs);
			int slot = assignSlot(result);
			int folded = lhs.constant ^ rhs.constant;
			emit("    li $t2, " + std::to_string(folded));
			emit("    sw $t2, " + memRef(slot));
			return;
		}
		loadValue(lhs, "$t0");
		loadValue(rhs, "$t1");
		emit("    xor $t2, $t0, $t1");
		int slot = assignSlot(result);
		emit("    sw $t2, " + memRef(slot));
	}

	void handleICmp(const std::string& result, const std::string& rest) {
		std::string trimmed = trim(rest);
		std::size_t spacePos = trimmed.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string cond = trimmed.substr(0, spacePos);
		std::string remaining = trim(trimmed.substr(spacePos + 1));
		spacePos = remaining.find(' ');
		if (spacePos == std::string::npos) {
			return;
		}
		std::string operandsText = trim(remaining.substr(spacePos + 1));
		auto operands = splitTopLevelComma(operandsText);
		if (operands.size() != 2) {
			return;
		}
		Operand lhs = parseValue(operands[0]);
		Operand rhs = parseValue(operands[1]);
		if (isUnusedResult(result)) {
			dropUse(lhs);
			dropUse(rhs);
			return;
		}
		auto recordCmp = [&]() {
			cmpPending_.valid = true;
			cmpPending_.resultName = result;
			cmpPending_.cond = cond;
			cmpPending_.lhs = lhs;
			cmpPending_.rhs = rhs;
		};
		int folded = 0;
		if (options_.enableConstantFolding && tryFoldICmp(cond, lhs, rhs, folded)) {
			dropUse(lhs);
			dropUse(rhs);
			int slot = assignSlot(result);
			emit("    li $t2, " + std::to_string(folded));
			emit("    sw $t2, " + memRef(slot));
			return;
		}

		// Prefer immediate compares when one operand is a small constant.
		if (rhs.kind == OperandKind::Constant && lhs.kind != OperandKind::Constant && fitsSigned16(rhs.constant)) {
			int slot = assignSlot(result);
			loadValue(lhs, "$t0");
			if (cond == "slt") {
				emit("    slti $t2, $t0, " + std::to_string(rhs.constant));
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
			if (cond == "sge") {
				emit("    slti $t2, $t0, " + std::to_string(rhs.constant));
				emit("    xori $t2, $t2, 1");
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
			if (cond == "sle" && fitsSigned16(rhs.constant + 1)) {
				emit("    slti $t2, $t0, " + std::to_string(rhs.constant + 1));
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
			if (cond == "sgt" && fitsSigned16(rhs.constant + 1)) {
				emit("    slti $t2, $t0, " + std::to_string(rhs.constant + 1));
				emit("    xori $t2, $t2, 1");
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
			if (cond == "eq" && rhs.constant == 0) {
				emit("    sltiu $t2, $t0, 1");
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
			if (cond == "ne" && rhs.constant == 0) {
				emit("    sltu $t2, $zero, $t0");
				emit("    sw $t2, " + memRef(slot));
				recordCmp();
				return;
			}
		}
		loadValue(lhs, "$t0");
		loadValue(rhs, "$t1");

		if (cond == "slt") {
			emit("    slt $t2, $t0, $t1");
		} else if (cond == "sgt") {
			emit("    slt $t2, $t1, $t0");
		} else if (cond == "sle") {
			emit("    slt $t2, $t1, $t0");
			emit("    xori $t2, $t2, 1");
		} else if (cond == "sge") {
			emit("    slt $t2, $t0, $t1");
			emit("    xori $t2, $t2, 1");
		} else if (cond == "eq") {
			emit("    subu $t2, $t0, $t1");
			emit("    sltiu $t2, $t2, 1");
		} else if (cond == "ne") {
			emit("    subu $t2, $t0, $t1");
			emit("    sltu $t2, $zero, $t2");
		} else {
			emit("    subu $t2, $t0, $t1");
			emit("    sltiu $t2, $t2, 1");
		}
		int slot = assignSlot(result);
		emit("    sw $t2, " + memRef(slot));
		recordCmp();
	}

	void handleBranch(const std::string& rest) {
		std::string trimmed = trim(rest);
		std::string sourceLabel = currentLabel_;
		if (trimmed.rfind("label", 0) == 0) {
			std::size_t percent = trimmed.find('%');
			if (percent == std::string::npos) {
				return;
			}
			std::string label = trimmed.substr(percent + 1);
			emitPhiMovesForEdge(sourceLabel, label);
			emit("    j " + labelName(label));
			emit("    nop");
			return;
		}
		auto parts = splitTopLevelComma(trimmed);
		if (parts.size() != 3) {
			return;
		}
		TypedOperand cond = parseTypedOperand(parts[0]);
		std::string trueLabel = parseLabel(parts[1]);
		std::string falseLabel = parseLabel(parts[2]);

		bool canFuseCmp = cond.operand.kind == OperandKind::SSA && cmpPending_.valid && cond.operand.name == cmpPending_.resultName;
		if (canFuseCmp) {
			Operand lhs = cmpPending_.lhs;
			Operand rhs = cmpPending_.rhs;
			const std::string& c = cmpPending_.cond;
			loadValue(lhs, "$t0");
			loadValue(rhs, "$t1");
			std::string falseStub = nextStubLabel("phi_false");
			if (c == "slt") {
				emit("    slt $t2, $t0, $t1");
				emit("    beq $t2, $zero, " + falseStub);
				emit("    nop");
			} else if (c == "sgt") {
				emit("    slt $t2, $t1, $t0");
				emit("    beq $t2, $zero, " + falseStub);
				emit("    nop");
			} else if (c == "sle") {
				emit("    slt $t2, $t1, $t0");
				emit("    bne $t2, $zero, " + falseStub);
				emit("    nop");
			} else if (c == "sge") {
				emit("    slt $t2, $t0, $t1");
				emit("    bne $t2, $zero, " + falseStub);
				emit("    nop");
			} else if (c == "eq") {
				emit("    bne $t0, $t1, " + falseStub);
				emit("    nop");
			} else if (c == "ne") {
				emit("    beq $t0, $t1, " + falseStub);
				emit("    nop");
			} else {
				loadValue(cond.operand, "$t0");
				falseStub = nextStubLabel("phi_false_generic");
				emit("    beq $t0, $zero, " + falseStub);
				emit("    nop");
			}

			emitPhiMovesForEdge(sourceLabel, trueLabel);
			emit("    j " + labelName(trueLabel));
			emit("    nop");
			emit(falseStub + ":");
			emitPhiMovesForEdge(sourceLabel, falseLabel);
			emit("    j " + labelName(falseLabel));
			emit("    nop");
			cmpPending_.valid = false;
			return;
		}

		loadValue(cond.operand, "$t0");
		std::string falseStub = nextStubLabel("phi_false");
		emit("    beq $t0, $zero, " + falseStub);
		emit("    nop");
		emitPhiMovesForEdge(sourceLabel, trueLabel);
		emit("    j " + labelName(trueLabel));
		emit("    nop");
		emit(falseStub + ":");
		emitPhiMovesForEdge(sourceLabel, falseLabel);
		emit("    j " + labelName(falseLabel));
		emit("    nop");
		cmpPending_.valid = false;
	}

	static std::string parseLabel(const std::string& text) {
		std::string labelToken = trim(text);
		std::size_t percent = labelToken.find('%');
		if (percent == std::string::npos) {
			return labelToken;
		}
		return labelToken.substr(percent + 1);
	}

	void handleReturn(const std::string& rest) {
		std::string trimmed = trim(rest);
		if (trimmed == "void") {
			emit("    j " + exitLabel_);
			emit("    nop");
			return;
		}
		TypedOperand value = parseTypedOperand(trimmed);
		loadValue(value.operand, "$v0");
		emit("    j " + exitLabel_);
		emit("    nop");
	}

	void handleCall(const std::string& result, const std::string& rest, bool hasResult) {
		std::string trimmed = trim(rest);
		std::size_t namePos = trimmed.find('@');
		std::size_t argsStart = trimmed.find('(', namePos);
		std::size_t argsEnd = trimmed.rfind(')');
		if (namePos == std::string::npos || argsStart == std::string::npos || argsEnd == std::string::npos) {
			return;
		}
		std::string retType = trim(trimmed.substr(0, namePos));
		std::string callee = trimmed.substr(namePos + 1, argsStart - namePos - 1);
		std::string argsText = trimmed.substr(argsStart + 1, argsEnd - argsStart - 1);
		auto args = splitTopLevelComma(argsText);
		std::vector<TypedOperand> operands;
		operands.reserve(args.size());
		for (const auto& arg : args) {
			if (!trim(arg).empty()) {
				operands.push_back(parseTypedOperand(arg));
			}
		}

		if (callee == "putint") {
			if (!operands.empty()) {
				loadValue(operands.front().operand, "$a0");
			}
			emit("    li $v0, 1");
			emit("    syscall");
			return;
		}
		if (callee == "putstr") {
			if (!operands.empty()) {
				loadPointer(operands.front(), "$a0");
			}
			emit("    li $v0, 4");
			emit("    syscall");
			return;
		}
		if (callee == "putch") {
			if (!operands.empty()) {
				loadValue(operands.front().operand, "$a0");
			}
			emit("    li $v0, 11");
			emit("    syscall");
			return;
		}
		if (callee == "getint") {
			emit("    li $v0, 5");
			emit("    syscall");
			if (hasResult && !isUnusedResult(result)) {
				int slot = assignSlot(result);
				emit("    sw $v0, " + memRef(slot));
			}
			return;
		}

		for (auto it = operands.rbegin(); it != operands.rend(); ++it) {
			const TypedOperand& operand = *it;
			if (!trim(operand.type).empty() && operand.type.back() == '*') {
				loadPointer(operand, "$t0");
			} else {
				loadValue(operand.operand, "$t0");
			}
			emit("    addiu $sp, $sp, -4");
			emit("    sw $t0, 0($sp)");
		}
		emit("    jal " + callee);
		emit("    nop");
		if (!operands.empty()) {
			emit("    addiu $sp, $sp, " + std::to_string(static_cast<int>(operands.size()) * 4));
		}
		if (hasResult && retType != "void" && !isUnusedResult(result)) {
			int slot = assignSlot(result);
			emit("    sw $v0, " + memRef(slot));
		}
	}

	void handleGetElementPtr(const std::string& result, std::string rest) {
		rest = trim(rest);
		if (rest.rfind("inbounds", 0) == 0) {
			rest = trim(rest.substr(8));
		}
		auto parts = splitTopLevelComma(rest);
		if (parts.size() < 2) {
			return;
		}
		TypedOperand basePtr = parseTypedOperand(parts[1]);

		TypeDescriptor descriptor;
		std::string typeDesc = parts.empty() ? std::string{} : trim(parts.front());
		while (!typeDesc.empty() && typeDesc.back() == '*') {
			typeDesc.pop_back();
		}
		if (typeDesc.empty()) {
			typeDesc = basePtr.type;
			while (!typeDesc.empty() && typeDesc.back() == '*') {
				typeDesc.pop_back();
			}
		}
		if (!typeDesc.empty()) {
			descriptor = parseTypeDescriptor(typeDesc);
		}
		std::vector<TypedOperand> indices;
		for (std::size_t i = 2; i < parts.size(); ++i) {
			indices.push_back(parseTypedOperand(parts[i]));
		}
		if (isUnusedResult(result)) {
			dropUse(basePtr.operand);
			for (const auto& idx : indices) {
				dropUse(idx.operand);
			}
			return;
		}
		int constantOffset = 0;
		bool hasRuntimeOffset = false;

		auto computeStride = [&](std::size_t indexPos) {
			if (descriptor.dimensions.empty()) {
				return descriptor.baseSize;
			}
			if (indexPos == 0) {
				int total = descriptor.baseSize;
				for (int dim : descriptor.dimensions) {
					total *= dim;
				}
				return total;
			}
			std::size_t dimPos = indexPos - 1;
			if (dimPos >= descriptor.dimensions.size()) {
				return descriptor.baseSize;
			}
			int stride = descriptor.baseSize;
			for (std::size_t k = dimPos + 1; k < descriptor.dimensions.size(); ++k) {
				stride *= descriptor.dimensions[k];
			}
			return stride;
		};

		for (std::size_t i = 0; i < indices.size(); ++i) {
			int stride = computeStride(i);
			Operand indexOperand = indices[i].operand;
			if (indexOperand.kind == OperandKind::Constant || indexOperand.kind == OperandKind::Null) {
				constantOffset += indexOperand.constant * stride;
				continue;
			}
			loadValue(indexOperand, "$t1");
			if (stride == 1) {
				// nothing
			} else if (isPowerOfTwo(stride)) {
				int shift = log2OfPowerOfTwo(stride);
				emit("    sll $t1, $t1, " + std::to_string(shift));
			} else {
				emit("    li $t3, " + std::to_string(stride));
				emit("    mul $t1, $t1, $t3");
			}
			if (!hasRuntimeOffset) {
				emit("    move $t2, $t1");
				hasRuntimeOffset = true;
			} else {
				emit("    addu $t2, $t2, $t1");
			}
		}

		if (!hasRuntimeOffset && basePtr.operand.kind == OperandKind::Global && constantOffset != 0) {
			emit("    la $t0, " + mangleSymbol(basePtr.operand.name) + " + " + std::to_string(constantOffset));
		} else {
			loadPointer(basePtr, "$t0");
			if (hasRuntimeOffset) {
				emit("    addu $t0, $t0, $t2");
				if (constantOffset != 0) {
					emit("    addiu $t0, $t0, " + std::to_string(constantOffset));
				}
			} else if (constantOffset != 0) {
				if (basePtr.operand.kind == OperandKind::Global) {
					emit("    la $t0, " + mangleSymbol(basePtr.operand.name) + " + " + std::to_string(constantOffset));
				} else {
					emit("    addiu $t0, $t0, " + std::to_string(constantOffset));
				}
			}
		}

		int slot = assignSlot(result);
		emit("    sw $t0, " + memRef(slot));
	}

	void loadValue(const Operand& operand, const std::string& reg) {
		switch (operand.kind) {
		case OperandKind::SSA: {
			auto it = valueOffsets_.find(operand.name);
			if (it != valueOffsets_.end()) {
				emit("    lw " + reg + ", " + memRef(it->second));
				dropUse(operand);
				return;
			}
			auto pit = paramOffsets_.find(operand.name);
			if (pit != paramOffsets_.end()) {
				emit("    lw " + reg + ", " + std::to_string(pit->second) + "($fp)");
				dropUse(operand);
				return;
			}
			emit("    move " + reg + ", $zero");
			dropUse(operand);
			break;
		}
		case OperandKind::Constant:
			emit("    li " + reg + ", " + std::to_string(operand.constant));
			break;
		case OperandKind::Global:
			emit("    la " + reg + ", " + mangleSymbol(operand.name));
			emit("    lw " + reg + ", 0(" + reg + ")");
			break;
		case OperandKind::Null:
			emit("    move " + reg + ", $zero");
			break;
		}
	}

	void loadPointer(const TypedOperand& operand, const std::string& reg) {
		const Operand& value = operand.operand;
		switch (value.kind) {
		case OperandKind::SSA: {
			auto it = valueOffsets_.find(value.name);
			if (it != valueOffsets_.end()) {
				emit("    lw " + reg + ", " + memRef(it->second));
				dropUse(value);
				return;
			}
			auto pit = paramOffsets_.find(value.name);
			if (pit != paramOffsets_.end()) {
				emit("    lw " + reg + ", " + std::to_string(pit->second) + "($fp)");
				dropUse(value);
				return;
			}
			emit("    move " + reg + ", $zero");
			dropUse(value);
			break;
		}
		case OperandKind::Global:
			emit("    la " + reg + ", " + mangleSymbol(value.name));
			break;
		case OperandKind::Constant:
			emit("    li " + reg + ", " + std::to_string(value.constant));
			break;
		case OperandKind::Null:
			emit("    move " + reg + ", $zero");
			break;
		}
	}

	const FunctionIR& fn_;
	OptimizationOptions options_;
	std::vector<std::string>& sink_;
	std::vector<std::string> body_;
	std::unordered_map<std::string, int> valueOffsets_;
	std::unordered_map<std::string, int> paramOffsets_;
	std::unordered_map<std::string, std::string> labelNames_;
	std::unordered_map<std::string, std::vector<PhiAssignment>> phiIncoming_;
	std::unordered_map<std::string, int> useCount_;
	std::size_t slotCount_{0};
	int frameSize_{16};
	std::string exitLabel_;
	std::string currentLabel_{"entry"};
	int tempLabelCounter_{0};
	struct CmpPending {
		bool valid{false};
		std::string resultName;
		std::string cond;
		Operand lhs;
		Operand rhs;
	};
	CmpPending cmpPending_{};
};


class MIPSGeneratorImpl {
public:
	explicit MIPSGeneratorImpl(const OptimizationOptions& options)
		: options_(options) {}

	void generate(const std::string& irFile, const std::string& outputFile) {
		IRParser parser(module_);
		parser.parse(irFile);
		emitMIPS(outputFile);
	}

private:
	void emitMIPS(const std::string& filename) {
		std::ofstream out(filename);
		if (!out.is_open()) {
			throw std::runtime_error("failed to open MIPS output file: " + filename);
		}

		out << ".data\n";
		// emit scalar globals
		for (const auto& global : module_.globals) {
			out << mangleSymbol(global.name) << ":\n";
			out << "    .word " << global.value << "\n";
			out << "    .align 2\n";
		}
		// emit arrays
		for (const auto& arr : module_.arrays) {
			out << mangleSymbol(arr.name) << ":\n";
			out << "    .word ";
			for (std::size_t i = 0; i < arr.elems.size(); ++i) {
				if (i != 0) out << ", ";
				out << arr.elems[i];
			}
			out << "\n";
			out << "    .align 2\n";
		}
		// emit string literals
		for (const auto& literal : module_.strings) {
			out << mangleSymbol(literal.name) << ":\n";
			out << "    .byte ";
			for (std::size_t i = 0; i < literal.bytes.size(); ++i) {
				if (i != 0) {
					out << ", ";
				}
				out << literal.bytes[i];
			}
			out << "\n";
			out << "    .align 2\n";
		}
		out << "\n\n";
		out << ".text\n";
		out << ".globl _entry\n";
		out << "_entry:\n";
		out << "    jal main\n";
		out << "    nop\n";
		out << "    li $v0, 10\n";
		out << "    syscall\n";
		out << "\n";

		for (const auto& fn : module_.functions) {
			if (fn.name == "main") {
				out << ".globl main\n";
				break;
			}
		}

		for (const auto& fn : module_.functions) {
			std::vector<std::string> body;
			FunctionGenerator generator(fn, options_, body);
			generator.generate();
			for (const auto& line : body) {
				if (line.empty()) {
					out << "\n";
				} else {
					out << line << "\n";
				}
			}
		}
	}

	OptimizationOptions options_;
	ModuleIR module_;
};

} // namespace

void MIPSGenerator::generate(const std::string& irFile, const std::string& outputFile) {
	generate(irFile, outputFile, defaultOptimizationOptions());
}

void MIPSGenerator::generate(const std::string& irFile, const std::string& outputFile, const OptimizationOptions& options) {
	MIPSGeneratorImpl impl(options);
	impl.generate(irFile, outputFile);
}

} // namespace backend
