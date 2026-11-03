// Node 26's V8 (14) hands Math.pow and `**` to the platform's std::pow, which rounds differently on macOS, glibc and Windows
// and isn't the fdlibm pow the vectors and keel::jsmath pin. --no-use-std-math-pow puts V8's own back, the pow Node 22 ran.
// The package scripts pass it; importing this first sets it for a tool run directly. V8 honours it at once, compiled code too.
import { setFlagsFromString } from "node:v8";

if (!process.execArgv.includes("--no-use-std-math-pow")) setFlagsFromString("--no-use-std-math-pow");
