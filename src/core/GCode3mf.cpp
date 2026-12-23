// SlicerStudio - .gcode.3mf export (3MF archive that contains the sliced G-code)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "GCode3mf.hpp"

#include "GCode.hpp"
#include "Slicer.hpp"

#include "miniz.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

namespace ss {
namespace GCode3mf {

namespace {

std::string xmlEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 16);
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string jsonEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return std::string(buf);
}

} // namespace

std::string makeZipBytes(const std::string& gcode, const Settings& s, const std::string& modelName) {
    mz_zip_archive zip;
    mz_zip_zero_struct(&zip);
    if (!mz_zip_writer_init_heap(&zip, 0, gcode.size() + 8192)) return "";

    const std::string title = modelName.empty() ? std::string("SlicerStudio model") : modelName;

    const std::string contentTypes =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        " <Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
        " <Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
        " <Default Extension=\"gcode\" ContentType=\"application/octet-stream\"/>\n"
        " <Default Extension=\"json\" ContentType=\"application/json\"/>\n"
        " <Default Extension=\"config\" ContentType=\"application/xml\"/>\n"
        "</Types>\n";

    const std::string rels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
        "</Relationships>\n";

    const std::string modelXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n"
        " <metadata name=\"Title\">" + xmlEscape(title) + "</metadata>\n"
        " <metadata name=\"Application\">SlicerStudio " + xmlEscape(Slicer::VERSION) + "</metadata>\n"
        " <resources>\n"
        "  <object id=\"1\" type=\"model\" name=\"" + xmlEscape(title) + "\">\n"
        "   <mesh>\n"
        "    <vertices/>\n"
        "    <triangles/>\n"
        "   </mesh>\n"
        "  </object>\n"
        " </resources>\n"
        " <build>\n"
        "  <item objectid=\"1\"/>\n"
        " </build>\n"
        "</model>\n";

    const std::string plateJson =
        "{\n"
        " \"printer_settings_id\": \"SlicerStudio\",\n"
        " \"model\": \"" + jsonEscape(title) + "\",\n"
        " \"bed_size\": [" + fmt("%.2f", (double)s.bedSizeX) + ", " + fmt("%.2f", (double)s.bedSizeY) + ", " +
            fmt("%.2f", (double)s.bedSizeZ) + "],\n"
        " \"nozzle_diameter\": " + fmt("%.3f", (double)s.nozzleDiameter) + ",\n"
        " \"layer_height\": " + fmt("%.3f", (double)s.layerHeight) + ",\n"
        " \"line_width\": " + fmt("%.3f", (double)s.lineWidth) + ",\n"
        " \"infill_density\": " + fmt("%.1f", (double)s.infillDensity) + ",\n"
        " \"nozzle_temperature\": " + fmt("%.0f", (double)s.nozzleTemp) + ",\n"
        " \"bed_temperature\": " + fmt("%.0f", (double)s.bedTemp) + ",\n"
        " \"gcode_flavour\": \"" + jsonEscape(GCodeWriter::flavorName(s)) + "\"\n"
        "}\n";

    const std::string modelSettings =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<config>\n"
        " <plate>\n"
        "  <metadata key=\"plater_id\" value=\"1\"/>\n"
        "  <metadata key=\"plater_name\" value=\"" + xmlEscape(title) + "\"/>\n"
        "  <model_instance>\n"
        "   <metadata key=\"object_id\" value=\"1\"/>\n"
        "   <metadata key=\"instance_id\" value=\"0\"/>\n"
        "  </model_instance>\n"
        " </plate>\n"
        "</config>\n";

    struct Entry {
        const char* name;
        const std::string* data;
    };
    const Entry entries[] = {
        {"[Content_Types].xml", &contentTypes},
        {"_rels/.rels", &rels},
        {"3D/3dmodel.model", &modelXml},
        {"Metadata/plate_1.gcode", &gcode},
        {"Metadata/plate_1.json", &plateJson},
        {"Metadata/model_settings.config", &modelSettings},
    };
    bool ok = true;
    for (const Entry& e : entries) {
        mz_uint level = (e.data == &gcode) ? (mz_uint)MZ_BEST_SPEED : (mz_uint)6;
        if (!mz_zip_writer_add_mem(&zip, e.name, e.data->data(), e.data->size(), level)) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        mz_zip_writer_end(&zip);
        return "";
    }
    void* buf = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &buf, &size)) {
        mz_zip_writer_end(&zip);
        return "";
    }
    std::string out;
    if (buf != nullptr && size > 0) out.assign((const char*)buf, size);
    mz_free(buf);
    mz_zip_writer_end(&zip);
    return out;
}

bool write(const std::string& gcode, const Settings& s, const std::string& modelName, const std::string& path) {
    std::string bytes = makeZipBytes(gcode, s, modelName);
    if (bytes.empty()) return false;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(bytes.data(), (std::streamsize)bytes.size());
    return (bool)f;
}

} // namespace GCode3mf
} // namespace ss
