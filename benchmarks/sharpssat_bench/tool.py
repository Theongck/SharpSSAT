"""BenchExec tool info for the SSAT modes of SharpSSAT."""

import re
from fractions import Fraction

from benchexec import result
from benchexec.tools.template import BaseTool2


PATTERNS = {
    "probability": r"# satisfying probability = (\S+)",
    "decisions": r"decisions\s+(\d+)",
    "conflicts": r"conflicts\s+(\d+)",
    "stores": r"cache \(stores / hits\)\s+(\d+)/\d+",
    "hits": r"cache \(stores / hits\)\s+\d+/(\d+)",
}


class Tool(BaseTool2):
    def name(self):
        return "SharpSSAT"

    def executable(self, tool_locator):
        return tool_locator.find_executable("SharpSSAT")

    def get_value_from_output(self, output, identifier):
        matches = re.findall("^" + PATTERNS[identifier] + r"[ \t]*$", output.text, re.MULTILINE)
        return matches[0] if len(matches) == 1 else None

    def determine_result(self, run):
        # Leave signal, exit-code and resource-limit details to BenchExec.
        if run.was_terminated or run.exit_code.signal or run.exit_code.value:
            return result.RESULT_ERROR
        value = self.get_value_from_output(run.output, "probability")
        try:
            if value and 0 <= Fraction(value) <= 1:
                return result.RESULT_DONE
        except (ValueError, ZeroDivisionError):
            pass
        return "INVALID OUTPUT"
