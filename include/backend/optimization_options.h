#pragma once

namespace backend {

struct OptimizationOptions {
	bool enableConstantFolding{true};
	bool enableStrengthReduction{true};
};

OptimizationOptions defaultOptimizationOptions();

} // namespace backend
