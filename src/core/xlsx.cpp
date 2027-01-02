#include "core/xlsx.hpp"

#include <string_view>

namespace it3180 {
namespace {

void appendInteger(std::string& output, std::uint32_t value, int bytes)
{
    for (int index = 0; index < bytes; ++index) {
        output.push_back(static_cast<char>(value & 0xffU));
        value >>= 8;
    }
}

std::uint32_t crc32(std::string_view content)
{
    std::uint32_t checksum = 0xffffffffU;
    for (const unsigned char byte : content) {
        checksum ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            checksum = (checksum >> 1) ^ ((checksum & 1U) ? 0xedb88320U : 0);
        }
    }
    return ~checksum;
}

void zipEntry(std::string& archive, std::string& directory, std::string_view name,
              std::string_view content)
{
    const std::uint32_t offset = archive.size();
    std::string metadata;
    appendInteger(metadata, 20, 2);         // ZIP 2.0
    appendInteger(metadata, 0, 4);          // Cờ và phương thức lưu nguyên nội dung
    appendInteger(metadata, 0x00210000, 4); // 1980-01-01
    appendInteger(metadata, crc32(content), 4);
    appendInteger(metadata, content.size(), 4);
    appendInteger(metadata, content.size(), 4);
    appendInteger(metadata, name.size(), 2);
    appendInteger(metadata, 0, 2); // Không có trường mở rộng

    appendInteger(archive, 0x04034b50, 4);
    archive += metadata;
    archive += name;
    archive += content;
    appendInteger(directory, 0x02014b50, 4);
    appendInteger(directory, 20, 2);
    directory += metadata;
    appendInteger(directory, 0, 4); // Độ dài chú thích và số đĩa
    appendInteger(directory, 0, 2); // Thuộc tính nội bộ
    appendInteger(directory, 0, 4); // Thuộc tính bên ngoài
    appendInteger(directory, offset, 4);
    directory += name;
}

std::string escapedXml(std::string_view value)
{
    std::string result;
    for (const unsigned char ch : value) {
        switch (ch) {
            case '&':
                result += "&amp;";
                break;
            case '<':
                result += "&lt;";
                break;
            case '>':
                result += "&gt;";
                break;
            case '"':
                result += "&quot;";
                break;
            case '\'':
                result += "&apos;";
                break;
            case '\n':
                result += "&#10;";
                break;
            case '\r':
                result += "&#13;";
                break;
            case '\t':
                result += "&#9;";
                break;
            default:
                if (ch >= 32)
                    result += static_cast<char>(ch);
        }
    }
    return result;
}

} // namespace

std::string makeSpreadsheet(const std::vector<SpreadsheetRow>& rows)
{
    std::string sheet =
        R"(<?xml version="1.0" encoding="UTF-8"?><worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetData>)";
    for (const auto& row : rows) {
        sheet += "<row>";
        for (const auto& cell : row) {
            if (const auto* text = std::get_if<std::string>(&cell)) {
                // Kiểu chuỗi nội tuyến giữ nguyên số căn và luôn tránh diễn giải thành công thức.
                sheet += R"(<c t="inlineStr"><is><t xml:space="preserve">)" + escapedXml(*text) +
                         "</t></is></c>";
            }
            else {
                sheet += "<c><v>" + std::to_string(std::get<std::int64_t>(cell)) + "</v></c>";
            }
        }
        sheet += "</row>";
    }
    sheet += "</sheetData></worksheet>";
    std::string archive, directory;
    zipEntry(
        archive, directory, "[Content_Types].xml",
        R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/></Types>)");
    zipEntry(
        archive, directory, "_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>)");
    zipEntry(
        archive, directory, "xl/workbook.xml",
        R"(<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets><sheet name="BlueMoon" sheetId="1" r:id="rId1"/></sheets></workbook>)");
    zipEntry(
        archive, directory, "xl/_rels/workbook.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/></Relationships>)");
    zipEntry(archive, directory, "xl/worksheets/sheet1.xml", sheet);
    const auto offset = archive.size();
    archive += directory;
    appendInteger(archive, 0x06054b50, 4);
    appendInteger(archive, 0, 4);
    appendInteger(archive, 5, 2);
    appendInteger(archive, 5, 2);
    appendInteger(archive, directory.size(), 4);
    appendInteger(archive, offset, 4);
    appendInteger(archive, 0, 2);
    return archive;
}

} // namespace it3180
