#pragma once

#include <string>

namespace backend {

class MIPSGenerator {
public:
	MIPSGenerator() = default;

	void generate(const std::string& irFile, const std::string& outputFile);
};

} // namespace backend
