// Export.h - CSV- und GPX-Export aufgezeichneter Positionen
#pragma once

#include <string>
#include <vector>

#include "Types.h"

// CSV (UTF-8 mit BOM). germanExcel=true: Semikolon als Trennzeichen und Dezimalkomma.
bool ExportCsv(const std::wstring& path, const std::vector<PositionSample>& samples, bool germanExcel,
               std::wstring& error);

// GPX 1.1 (Track mit einem Segment).
bool ExportGpx(const std::wstring& path, const std::vector<PositionSample>& samples, std::wstring& error);
