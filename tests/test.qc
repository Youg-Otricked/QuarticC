
namespace Exported {
    #include <IO, std/io.hqc>
}

enum ErrorCodes {
    DivisionByZero;
    NegativeFactorial;
    Overflow;
}
type Res<T> = T | ErrorCodes;

Res<double> divide(double lhs, double rhs) {
    if (rhs == 0.0) return ErrorCodes.DivisionByZero;
    return lhs / rhs;
}
Res<addr_t> factorial(int num) {
    if (num < 0) return ErrorCodes.NegativeFactorial;
    if (num > 12) return ErrorCodes.Overflow; // 12! is the maxmimum factorial that fits in the size of addr_t on a sane platform
    addr_t result = 1;
    for (int i = 2; i <= num; i++) {
        result *= i;
    }
    return result;
}
// Don't touch above this line.
type Result = double | ErrorCodes;
Result operationX2(double lhs, char op, double rhs = 0.0) {
    if (op == '/') {
        double result = try divide(lhs, rhs); // handle error here!
        return result * 2.0; 
    } else if (op == '!') {
        addr_t result = try factorial(`to_int(lhs)); // handle error here!
        return `to_double(result) * 2.0;
    }
    unreachable;
}
int main() {
    double result = operationX2(123, '/') catch (e) {
        IO::qout(match(e as ErrorCodes) returning char* {
            ErrorCodes.DivisionByZero => "DivisionByZero\n";
            default => unreachable;
        });
        1.0;
    }; // catch value, print the error's name (e.g. DivisionByZero for ErrorCodes.DivisionByZero) with a newline (hint: use a switch), produce the value 1.0
    result = operationX2(21, '!') catch (e) {
        IO::qout(match(e as ErrorCodes) returning char* {
            ErrorCodes.NegativeFactorial => "DivisionByZero\n";
            ErrorCodes.Overflow => "Overflow\n";
            default => unreachable;
        });
        2.0;
    }; // above, but use a match for the two possible values with a default => unreachable arm, and produce the value 2.0
    result = operationX2(-1, '!') catch (e) {
        IO::qout(match(e as ErrorCodes) returning char* {
            ErrorCodes.NegativeFactorial => "DivisionByZero\n";
            ErrorCodes.Overflow => "Overflow\n";
            default => unreachable;
        });
        2.0;
    }; // same as above
    result = operationX2(123, '/', 32) catch unreachable; // just a little trick to unwrap the error
    return 0;
}
