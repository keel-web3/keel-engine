// Stands in for a renderer: counts what the screen says.
namespace stubs::ui {
void title(const std::string&) {}
void note(const std::string&) {}
void line(const std::string&) {}
void alert(const std::string&) {}
void cell(const std::string&, const std::string&) {}
void button(const std::string&, bool, const std::string&, std::vector<double>) {}
void row() {}
}
