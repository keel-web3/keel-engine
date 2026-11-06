  if (const char* frames = std::getenv("KEEL_XENIA_FRAMES"); frames && keel_refreshed) {
    static const char* next = frames;
    static unsigned long tick = 0;
    static unsigned long long pixels = 0;
    char* end;
    const unsigned long wanted = std::strtoul(next, &end, 10);
    if (end == next || (*end && *end != ',')) std::_Exit(3);
    if (tick++ == wanted) {
      ui::RawImage image;
      const wchar_t* dir = _wgetenv(L"KEEL_XENIA_OUT");
      if (!dir || !presenter->CaptureGuestOutput(image) ||
          image.width < 1 || image.height < 1 || image.width > 4096 || image.height > 4096 ||
          image.stride < size_t(image.width) * 4 ||
          image.data.size() < image.stride * (image.height - 1) + size_t(image.width) * 4) std::_Exit(5);
      pixels += static_cast<unsigned long long>(image.width) * image.height;
      if (pixels > 268435456ULL) std::_Exit(5);
      std::filesystem::path path = std::filesystem::path(dir) / (L"frame-" + std::to_wstring(wanted) + L".ppm");
      std::ofstream file(path, std::ios::binary | std::ios::out);
      if (!file) std::_Exit(6);
      file << "P6\n" << image.width << " " << image.height << "\n255\n";
      for (unsigned y = 0; y < image.height; y++) {
        const auto* row = image.data.data() + image.stride * y;
        for (unsigned x = 0; x < image.width; x++) file.write(reinterpret_cast<const char*>(row + 4*x), 3);
      }
      file.close();
      if (!file) std::_Exit(6);
      if (*end == ',') next = end + 1;
      else std::_Exit(0);
    }
  }
