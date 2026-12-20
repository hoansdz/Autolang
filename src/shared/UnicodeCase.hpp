#ifndef UNICODE_CASE_HPP
#define UNICODE_CASE_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Autolang {
namespace UnicodeCase {

struct CaseRun {
	uint32_t start;
	uint32_t end;
	int32_t delta;
	uint8_t step;
};

inline constexpr CaseRun kToLowerRuns[] = {
	{0x00C0u, 0x00D6u, 32, 1},
	{0x00D8u, 0x00DEu, 32, 1},
	{0x0100u, 0x012Eu, 1, 2},
	{0x0132u, 0x0136u, 1, 2},
	{0x0139u, 0x0147u, 1, 2},
	{0x014Au, 0x0176u, 1, 2},
	{0x0178u, 0x0178u, -121, 1},
	{0x0179u, 0x017Du, 1, 2},
	{0x0181u, 0x0181u, 210, 1},
	{0x0182u, 0x0184u, 1, 2},
	{0x0186u, 0x0186u, 206, 1},
	{0x0187u, 0x0187u, 1, 1},
	{0x0189u, 0x018Au, 205, 1},
	{0x018Bu, 0x018Bu, 1, 1},
	{0x018Eu, 0x018Eu, 79, 1},
	{0x018Fu, 0x018Fu, 202, 1},
	{0x0190u, 0x0190u, 203, 1},
	{0x0191u, 0x0191u, 1, 1},
	{0x0193u, 0x0193u, 205, 1},
	{0x0194u, 0x0194u, 207, 1},
	{0x0196u, 0x0196u, 211, 1},
	{0x0197u, 0x0197u, 209, 1},
	{0x0198u, 0x0198u, 1, 1},
	{0x019Cu, 0x019Cu, 211, 1},
	{0x019Du, 0x019Du, 213, 1},
	{0x019Fu, 0x019Fu, 214, 1},
	{0x01A0u, 0x01A4u, 1, 2},
	{0x01A6u, 0x01A6u, 218, 1},
	{0x01A7u, 0x01A7u, 1, 1},
	{0x01A9u, 0x01A9u, 218, 1},
	{0x01ACu, 0x01ACu, 1, 1},
	{0x01AEu, 0x01AEu, 218, 1},
	{0x01AFu, 0x01AFu, 1, 1},
	{0x01B1u, 0x01B2u, 217, 1},
	{0x01B3u, 0x01B5u, 1, 2},
	{0x01B7u, 0x01B7u, 219, 1},
	{0x01B8u, 0x01B8u, 1, 1},
	{0x01BCu, 0x01BCu, 1, 1},
	{0x01C4u, 0x01C4u, 2, 1},
	{0x01C5u, 0x01C5u, 1, 1},
	{0x01C7u, 0x01C7u, 2, 1},
	{0x01C8u, 0x01C8u, 1, 1},
	{0x01CAu, 0x01CAu, 2, 1},
	{0x01CBu, 0x01DBu, 1, 2},
	{0x01DEu, 0x01EEu, 1, 2},
	{0x01F1u, 0x01F1u, 2, 1},
	{0x01F2u, 0x01F4u, 1, 2},
	{0x01F6u, 0x01F6u, -97, 1},
	{0x01F7u, 0x01F7u, -56, 1},
	{0x01F8u, 0x021Eu, 1, 2},
	{0x0220u, 0x0220u, -130, 1},
	{0x0222u, 0x0232u, 1, 2},
	{0x023Au, 0x023Au, 10795, 1},
	{0x023Bu, 0x023Bu, 1, 1},
	{0x023Du, 0x023Du, -163, 1},
	{0x023Eu, 0x023Eu, 10792, 1},
	{0x0241u, 0x0241u, 1, 1},
	{0x0243u, 0x0243u, -195, 1},
	{0x0244u, 0x0244u, 69, 1},
	{0x0245u, 0x0245u, 71, 1},
	{0x0246u, 0x024Eu, 1, 2},
	{0x0370u, 0x0372u, 1, 2},
	{0x0376u, 0x0376u, 1, 1},
	{0x037Fu, 0x037Fu, 116, 1},
	{0x0386u, 0x0386u, 38, 1},
	{0x0388u, 0x038Au, 37, 1},
	{0x038Cu, 0x038Cu, 64, 1},
	{0x038Eu, 0x038Fu, 63, 1},
	{0x0391u, 0x03A1u, 32, 1},
	{0x03A3u, 0x03ABu, 32, 1},
	{0x03CFu, 0x03CFu, 8, 1},
	{0x03D8u, 0x03EEu, 1, 2},
	{0x03F4u, 0x03F4u, -60, 1},
	{0x03F7u, 0x03F7u, 1, 1},
	{0x03F9u, 0x03F9u, -7, 1},
	{0x03FAu, 0x03FAu, 1, 1},
	{0x03FDu, 0x03FFu, -130, 1},
	{0x0400u, 0x040Fu, 80, 1},
	{0x0410u, 0x042Fu, 32, 1},
	{0x0460u, 0x0480u, 1, 2},
	{0x048Au, 0x04BEu, 1, 2},
	{0x04C0u, 0x04C0u, 15, 1},
	{0x04C1u, 0x04CDu, 1, 2},
	{0x04D0u, 0x052Eu, 1, 2},
	{0x0531u, 0x0556u, 48, 1},
	{0x10A0u, 0x10C5u, 7264, 1},
	{0x10C7u, 0x10C7u, 7264, 1},
	{0x10CDu, 0x10CDu, 7264, 1},
	{0x13A0u, 0x13EFu, 38864, 1},
	{0x13F0u, 0x13F5u, 8, 1},
	{0x1C90u, 0x1CBAu, -3008, 1},
	{0x1CBDu, 0x1CBFu, -3008, 1},
	{0x1E00u, 0x1E94u, 1, 2},
	{0x1E9Eu, 0x1E9Eu, -7615, 1},
	{0x1EA0u, 0x1EFEu, 1, 2},
	{0x1F08u, 0x1F0Fu, -8, 1},
	{0x1F18u, 0x1F1Du, -8, 1},
	{0x1F28u, 0x1F2Fu, -8, 1},
	{0x1F38u, 0x1F3Fu, -8, 1},
	{0x1F48u, 0x1F4Du, -8, 1},
	{0x1F59u, 0x1F5Fu, -8, 2},
	{0x1F68u, 0x1F6Fu, -8, 1},
	{0x1F88u, 0x1F8Fu, -8, 1},
	{0x1F98u, 0x1F9Fu, -8, 1},
	{0x1FA8u, 0x1FAFu, -8, 1},
	{0x1FB8u, 0x1FB9u, -8, 1},
	{0x1FBAu, 0x1FBBu, -74, 1},
	{0x1FBCu, 0x1FBCu, -9, 1},
	{0x1FC8u, 0x1FCBu, -86, 1},
	{0x1FCCu, 0x1FCCu, -9, 1},
	{0x1FD8u, 0x1FD9u, -8, 1},
	{0x1FDAu, 0x1FDBu, -100, 1},
	{0x1FE8u, 0x1FE9u, -8, 1},
	{0x1FEAu, 0x1FEBu, -112, 1},
	{0x1FECu, 0x1FECu, -7, 1},
	{0x1FF8u, 0x1FF9u, -128, 1},
	{0x1FFAu, 0x1FFBu, -126, 1},
	{0x1FFCu, 0x1FFCu, -9, 1},
	{0x2126u, 0x2126u, -7517, 1},
	{0x212Au, 0x212Au, -8383, 1},
	{0x212Bu, 0x212Bu, -8262, 1},
	{0x2132u, 0x2132u, 28, 1},
	{0x2160u, 0x216Fu, 16, 1},
	{0x2183u, 0x2183u, 1, 1},
	{0x24B6u, 0x24CFu, 26, 1},
	{0x2C00u, 0x2C2Fu, 48, 1},
	{0x2C60u, 0x2C60u, 1, 1},
	{0x2C62u, 0x2C62u, -10743, 1},
	{0x2C63u, 0x2C63u, -3814, 1},
	{0x2C64u, 0x2C64u, -10727, 1},
	{0x2C67u, 0x2C6Bu, 1, 2},
	{0x2C6Du, 0x2C6Du, -10780, 1},
	{0x2C6Eu, 0x2C6Eu, -10749, 1},
	{0x2C6Fu, 0x2C6Fu, -10783, 1},
	{0x2C70u, 0x2C70u, -10782, 1},
	{0x2C72u, 0x2C72u, 1, 1},
	{0x2C75u, 0x2C75u, 1, 1},
	{0x2C7Eu, 0x2C7Fu, -10815, 1},
	{0x2C80u, 0x2CE2u, 1, 2},
	{0x2CEBu, 0x2CEDu, 1, 2},
	{0x2CF2u, 0x2CF2u, 1, 1},
	{0xA640u, 0xA66Cu, 1, 2},
	{0xA680u, 0xA69Au, 1, 2},
	{0xA722u, 0xA72Eu, 1, 2},
	{0xA732u, 0xA76Eu, 1, 2},
	{0xA779u, 0xA77Bu, 1, 2},
	{0xA77Du, 0xA77Du, -35332, 1},
	{0xA77Eu, 0xA786u, 1, 2},
	{0xA78Bu, 0xA78Bu, 1, 1},
	{0xA78Du, 0xA78Du, -42280, 1},
	{0xA790u, 0xA792u, 1, 2},
	{0xA796u, 0xA7A8u, 1, 2},
	{0xA7AAu, 0xA7AAu, -42308, 1},
	{0xA7ABu, 0xA7ABu, -42319, 1},
	{0xA7ACu, 0xA7ACu, -42315, 1},
	{0xA7ADu, 0xA7ADu, -42305, 1},
	{0xA7AEu, 0xA7AEu, -42308, 1},
	{0xA7B0u, 0xA7B0u, -42258, 1},
	{0xA7B1u, 0xA7B1u, -42282, 1},
	{0xA7B2u, 0xA7B2u, -42261, 1},
	{0xA7B3u, 0xA7B3u, 928, 1},
	{0xA7B4u, 0xA7C2u, 1, 2},
	{0xA7C4u, 0xA7C4u, -48, 1},
	{0xA7C5u, 0xA7C5u, -42307, 1},
	{0xA7C6u, 0xA7C6u, -35384, 1},
	{0xA7C7u, 0xA7C9u, 1, 2},
	{0xA7D0u, 0xA7D0u, 1, 1},
	{0xA7D6u, 0xA7D8u, 1, 2},
	{0xA7F5u, 0xA7F5u, 1, 1},
	{0xFF21u, 0xFF3Au, 32, 1},
	{0x10400u, 0x10427u, 40, 1},
	{0x104B0u, 0x104D3u, 40, 1},
	{0x10570u, 0x1057Au, 39, 1},
	{0x1057Cu, 0x1058Au, 39, 1},
	{0x1058Cu, 0x10592u, 39, 1},
	{0x10594u, 0x10595u, 39, 1},
	{0x10C80u, 0x10CB2u, 64, 1},
	{0x118A0u, 0x118BFu, 32, 1},
	{0x16E40u, 0x16E5Fu, 32, 1},
	{0x1E900u, 0x1E921u, 34, 1},
};

inline constexpr CaseRun kToUpperRuns[] = {
	{0x00B5u, 0x00B5u, 743, 1},
	{0x00E0u, 0x00F6u, -32, 1},
	{0x00F8u, 0x00FEu, -32, 1},
	{0x00FFu, 0x00FFu, 121, 1},
	{0x0101u, 0x012Fu, -1, 2},
	{0x0131u, 0x0131u, -232, 1},
	{0x0133u, 0x0137u, -1, 2},
	{0x013Au, 0x0148u, -1, 2},
	{0x014Bu, 0x0177u, -1, 2},
	{0x017Au, 0x017Eu, -1, 2},
	{0x017Fu, 0x017Fu, -300, 1},
	{0x0180u, 0x0180u, 195, 1},
	{0x0183u, 0x0185u, -1, 2},
	{0x0188u, 0x0188u, -1, 1},
	{0x018Cu, 0x018Cu, -1, 1},
	{0x0192u, 0x0192u, -1, 1},
	{0x0195u, 0x0195u, 97, 1},
	{0x0199u, 0x0199u, -1, 1},
	{0x019Au, 0x019Au, 163, 1},
	{0x019Eu, 0x019Eu, 130, 1},
	{0x01A1u, 0x01A5u, -1, 2},
	{0x01A8u, 0x01A8u, -1, 1},
	{0x01ADu, 0x01ADu, -1, 1},
	{0x01B0u, 0x01B0u, -1, 1},
	{0x01B4u, 0x01B6u, -1, 2},
	{0x01B9u, 0x01B9u, -1, 1},
	{0x01BDu, 0x01BDu, -1, 1},
	{0x01BFu, 0x01BFu, 56, 1},
	{0x01C5u, 0x01C5u, -1, 1},
	{0x01C6u, 0x01C6u, -2, 1},
	{0x01C8u, 0x01C8u, -1, 1},
	{0x01C9u, 0x01C9u, -2, 1},
	{0x01CBu, 0x01CBu, -1, 1},
	{0x01CCu, 0x01CCu, -2, 1},
	{0x01CEu, 0x01DCu, -1, 2},
	{0x01DDu, 0x01DDu, -79, 1},
	{0x01DFu, 0x01EFu, -1, 2},
	{0x01F2u, 0x01F2u, -1, 1},
	{0x01F3u, 0x01F3u, -2, 1},
	{0x01F5u, 0x01F5u, -1, 1},
	{0x01F9u, 0x021Fu, -1, 2},
	{0x0223u, 0x0233u, -1, 2},
	{0x023Cu, 0x023Cu, -1, 1},
	{0x023Fu, 0x0240u, 10815, 1},
	{0x0242u, 0x0242u, -1, 1},
	{0x0247u, 0x024Fu, -1, 2},
	{0x0250u, 0x0250u, 10783, 1},
	{0x0251u, 0x0251u, 10780, 1},
	{0x0252u, 0x0252u, 10782, 1},
	{0x0253u, 0x0253u, -210, 1},
	{0x0254u, 0x0254u, -206, 1},
	{0x0256u, 0x0257u, -205, 1},
	{0x0259u, 0x0259u, -202, 1},
	{0x025Bu, 0x025Bu, -203, 1},
	{0x025Cu, 0x025Cu, 42319, 1},
	{0x0260u, 0x0260u, -205, 1},
	{0x0261u, 0x0261u, 42315, 1},
	{0x0263u, 0x0263u, -207, 1},
	{0x0265u, 0x0265u, 42280, 1},
	{0x0266u, 0x0266u, 42308, 1},
	{0x0268u, 0x0268u, -209, 1},
	{0x0269u, 0x0269u, -211, 1},
	{0x026Au, 0x026Au, 42308, 1},
	{0x026Bu, 0x026Bu, 10743, 1},
	{0x026Cu, 0x026Cu, 42305, 1},
	{0x026Fu, 0x026Fu, -211, 1},
	{0x0271u, 0x0271u, 10749, 1},
	{0x0272u, 0x0272u, -213, 1},
	{0x0275u, 0x0275u, -214, 1},
	{0x027Du, 0x027Du, 10727, 1},
	{0x0280u, 0x0280u, -218, 1},
	{0x0282u, 0x0282u, 42307, 1},
	{0x0283u, 0x0283u, -218, 1},
	{0x0287u, 0x0287u, 42282, 1},
	{0x0288u, 0x0288u, -218, 1},
	{0x0289u, 0x0289u, -69, 1},
	{0x028Au, 0x028Bu, -217, 1},
	{0x028Cu, 0x028Cu, -71, 1},
	{0x0292u, 0x0292u, -219, 1},
	{0x029Du, 0x029Du, 42261, 1},
	{0x029Eu, 0x029Eu, 42258, 1},
	{0x0345u, 0x0345u, 84, 1},
	{0x0371u, 0x0373u, -1, 2},
	{0x0377u, 0x0377u, -1, 1},
	{0x037Bu, 0x037Du, 130, 1},
	{0x03ACu, 0x03ACu, -38, 1},
	{0x03ADu, 0x03AFu, -37, 1},
	{0x03B1u, 0x03C1u, -32, 1},
	{0x03C2u, 0x03C2u, -31, 1},
	{0x03C3u, 0x03CBu, -32, 1},
	{0x03CCu, 0x03CCu, -64, 1},
	{0x03CDu, 0x03CEu, -63, 1},
	{0x03D0u, 0x03D0u, -62, 1},
	{0x03D1u, 0x03D1u, -57, 1},
	{0x03D5u, 0x03D5u, -47, 1},
	{0x03D6u, 0x03D6u, -54, 1},
	{0x03D7u, 0x03D7u, -8, 1},
	{0x03D9u, 0x03EFu, -1, 2},
	{0x03F0u, 0x03F0u, -86, 1},
	{0x03F1u, 0x03F1u, -80, 1},
	{0x03F2u, 0x03F2u, 7, 1},
	{0x03F3u, 0x03F3u, -116, 1},
	{0x03F5u, 0x03F5u, -96, 1},
	{0x03F8u, 0x03F8u, -1, 1},
	{0x03FBu, 0x03FBu, -1, 1},
	{0x0430u, 0x044Fu, -32, 1},
	{0x0450u, 0x045Fu, -80, 1},
	{0x0461u, 0x0481u, -1, 2},
	{0x048Bu, 0x04BFu, -1, 2},
	{0x04C2u, 0x04CEu, -1, 2},
	{0x04CFu, 0x04CFu, -15, 1},
	{0x04D1u, 0x052Fu, -1, 2},
	{0x0561u, 0x0586u, -48, 1},
	{0x10D0u, 0x10FAu, 3008, 1},
	{0x10FDu, 0x10FFu, 3008, 1},
	{0x13F8u, 0x13FDu, -8, 1},
	{0x1C80u, 0x1C80u, -6254, 1},
	{0x1C81u, 0x1C81u, -6253, 1},
	{0x1C82u, 0x1C82u, -6244, 1},
	{0x1C83u, 0x1C84u, -6242, 1},
	{0x1C85u, 0x1C85u, -6243, 1},
	{0x1C86u, 0x1C86u, -6236, 1},
	{0x1C87u, 0x1C87u, -6181, 1},
	{0x1C88u, 0x1C88u, 35266, 1},
	{0x1D79u, 0x1D79u, 35332, 1},
	{0x1D7Du, 0x1D7Du, 3814, 1},
	{0x1D8Eu, 0x1D8Eu, 35384, 1},
	{0x1E01u, 0x1E95u, -1, 2},
	{0x1E9Bu, 0x1E9Bu, -59, 1},
	{0x1EA1u, 0x1EFFu, -1, 2},
	{0x1F00u, 0x1F07u, 8, 1},
	{0x1F10u, 0x1F15u, 8, 1},
	{0x1F20u, 0x1F27u, 8, 1},
	{0x1F30u, 0x1F37u, 8, 1},
	{0x1F40u, 0x1F45u, 8, 1},
	{0x1F51u, 0x1F57u, 8, 2},
	{0x1F60u, 0x1F67u, 8, 1},
	{0x1F70u, 0x1F71u, 74, 1},
	{0x1F72u, 0x1F75u, 86, 1},
	{0x1F76u, 0x1F77u, 100, 1},
	{0x1F78u, 0x1F79u, 128, 1},
	{0x1F7Au, 0x1F7Bu, 112, 1},
	{0x1F7Cu, 0x1F7Du, 126, 1},
	{0x1FB0u, 0x1FB1u, 8, 1},
	{0x1FBEu, 0x1FBEu, -7205, 1},
	{0x1FD0u, 0x1FD1u, 8, 1},
	{0x1FE0u, 0x1FE1u, 8, 1},
	{0x1FE5u, 0x1FE5u, 7, 1},
	{0x214Eu, 0x214Eu, -28, 1},
	{0x2170u, 0x217Fu, -16, 1},
	{0x2184u, 0x2184u, -1, 1},
	{0x24D0u, 0x24E9u, -26, 1},
	{0x2C30u, 0x2C5Fu, -48, 1},
	{0x2C61u, 0x2C61u, -1, 1},
	{0x2C65u, 0x2C65u, -10795, 1},
	{0x2C66u, 0x2C66u, -10792, 1},
	{0x2C68u, 0x2C6Cu, -1, 2},
	{0x2C73u, 0x2C73u, -1, 1},
	{0x2C76u, 0x2C76u, -1, 1},
	{0x2C81u, 0x2CE3u, -1, 2},
	{0x2CECu, 0x2CEEu, -1, 2},
	{0x2CF3u, 0x2CF3u, -1, 1},
	{0x2D00u, 0x2D25u, -7264, 1},
	{0x2D27u, 0x2D27u, -7264, 1},
	{0x2D2Du, 0x2D2Du, -7264, 1},
	{0xA641u, 0xA66Du, -1, 2},
	{0xA681u, 0xA69Bu, -1, 2},
	{0xA723u, 0xA72Fu, -1, 2},
	{0xA733u, 0xA76Fu, -1, 2},
	{0xA77Au, 0xA77Cu, -1, 2},
	{0xA77Fu, 0xA787u, -1, 2},
	{0xA78Cu, 0xA78Cu, -1, 1},
	{0xA791u, 0xA793u, -1, 2},
	{0xA794u, 0xA794u, 48, 1},
	{0xA797u, 0xA7A9u, -1, 2},
	{0xA7B5u, 0xA7C3u, -1, 2},
	{0xA7C8u, 0xA7CAu, -1, 2},
	{0xA7D1u, 0xA7D1u, -1, 1},
	{0xA7D7u, 0xA7D9u, -1, 2},
	{0xA7F6u, 0xA7F6u, -1, 1},
	{0xAB53u, 0xAB53u, -928, 1},
	{0xAB70u, 0xABBFu, -38864, 1},
	{0xFF41u, 0xFF5Au, -32, 1},
	{0x10428u, 0x1044Fu, -40, 1},
	{0x104D8u, 0x104FBu, -40, 1},
	{0x10597u, 0x105A1u, -39, 1},
	{0x105A3u, 0x105B1u, -39, 1},
	{0x105B3u, 0x105B9u, -39, 1},
	{0x105BBu, 0x105BCu, -39, 1},
	{0x10CC0u, 0x10CF2u, -64, 1},
	{0x118C0u, 0x118DFu, -32, 1},
	{0x16E60u, 0x16E7Fu, -32, 1},
	{0x1E922u, 0x1E943u, -34, 1},
};

template <size_t N>
inline uint32_t lookupRun(const CaseRun (&runs)[N], uint32_t cp) {
	size_t lo = 0;
	size_t hi = N;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		const CaseRun &r = runs[mid];
		if (cp < r.start) {
			hi = mid;
		} else if (cp > r.end) {
			lo = mid + 1;
		} else {
			if (r.step == 1 || ((cp - r.start) % r.step == 0)) {
				return static_cast<uint32_t>(static_cast<int64_t>(cp) + r.delta);
			}
			return cp;
		}
	}
	return cp;
}

inline uint32_t toLower(uint32_t cp) {
	if (cp < 0x80u) {
		return (cp >= 'A' && cp <= 'Z') ? (cp + 32u) : cp;
	}
	return lookupRun(kToLowerRuns, cp);
}

inline uint32_t toUpper(uint32_t cp) {
	if (cp < 0x80u) {
		return (cp >= 'a' && cp <= 'z') ? (cp - 32u) : cp;
	}
	return lookupRun(kToUpperRuns, cp);
}

inline bool isUpper(uint32_t cp) {
	if (cp < 0x80u) {
		return cp >= 'A' && cp <= 'Z';
	}
	return toLower(cp) != cp && toUpper(cp) == cp;
}

inline bool isLower(uint32_t cp) {
	if (cp < 0x80u) {
		return cp >= 'a' && cp <= 'z';
	}
	return toUpper(cp) != cp && toLower(cp) == cp;
}

inline bool decodeUtf8Next(std::string_view sv, size_t &idx, uint32_t &cp) {
	if (idx >= sv.size()) {
		cp = 0;
		return false;
	}
	uint8_t b0 = static_cast<uint8_t>(sv[idx]);
	if (b0 < 0x80u) {
		idx += 1;
		cp = b0;
		return true;
	}
	if ((b0 & 0xE0u) == 0xC0u) {
		if (b0 >= 0xC2u && idx + 1 < sv.size()) {
			uint8_t b1 = static_cast<uint8_t>(sv[idx + 1]);
			if ((b1 & 0xC0u) == 0x80u) {
				cp = (static_cast<uint32_t>(b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
				idx += 2;
				return true;
			}
		}
	} else if ((b0 & 0xF0u) == 0xE0u) {
		if (idx + 2 < sv.size()) {
			uint8_t b1 = static_cast<uint8_t>(sv[idx + 1]);
			uint8_t b2 = static_cast<uint8_t>(sv[idx + 2]);
			if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u &&
			    (b0 != 0xE0u || b1 >= 0xA0u) &&
			    (b0 != 0xEDu || b1 < 0xA0u)) {
				cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
				     (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
				     (b2 & 0x3Fu);
				idx += 3;
				return true;
			}
		}
	} else if ((b0 & 0xF8u) == 0xF0u) {
		if (b0 <= 0xF4u && idx + 3 < sv.size()) {
			uint8_t b1 = static_cast<uint8_t>(sv[idx + 1]);
			uint8_t b2 = static_cast<uint8_t>(sv[idx + 2]);
			uint8_t b3 = static_cast<uint8_t>(sv[idx + 3]);
			if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u &&
			    (b0 != 0xF0u || b1 >= 0x90u) &&
			    (b0 != 0xF4u || b1 <= 0x8Fu)) {
				cp = (static_cast<uint32_t>(b0 & 0x07u) << 18) |
				     (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
				     (static_cast<uint32_t>(b2 & 0x3Fu) << 6) |
				     (b3 & 0x3Fu);
				idx += 4;
				return true;
			}
		}
	}
	idx += 1;
	cp = b0;
	return false;
}

inline void appendUtf8(std::string &out, uint32_t cp) {
	if (cp <= 0x7Fu) {
		out.push_back(static_cast<char>(cp));
	} else if (cp <= 0x7FFu) {
		out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
		out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
	} else if (cp <= 0xFFFFu) {
		out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
		out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
		out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
	} else if (cp <= 0x10FFFFu) {
		out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
		out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
		out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
		out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
	}
}

template <typename MapFn>
inline std::string mapUtf8(std::string_view sv, MapFn mapCp) {
	std::string out;
	out.reserve(sv.size());
	size_t i = 0;
	while (i < sv.size()) {
		uint8_t b = static_cast<uint8_t>(sv[i]);
		if (b < 0x80u) {
			out.push_back(static_cast<char>(mapCp(b)));
			++i;
		} else {
			uint32_t cp = 0;
			if (decodeUtf8Next(sv, i, cp)) {
				appendUtf8(out, mapCp(cp));
			} else {
				out.push_back(static_cast<char>(cp));
			}
		}
	}
	return out;
}

inline std::string toLowerUtf8(std::string_view sv) {
	bool asciiOnly = true;
	for (unsigned char c : sv) {
		if (c >= 0x80u) {
			asciiOnly = false;
			break;
		}
	}
	if (asciiOnly) {
		std::string out(sv.size(), '\0');
		for (size_t i = 0; i < sv.size(); ++i) {
			char c = sv[i];
			out[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
		}
		return out;
	}
	return mapUtf8(sv, [](uint32_t cp) { return toLower(cp); });
}

inline std::string toUpperUtf8(std::string_view sv) {
	bool asciiOnly = true;
	for (unsigned char c : sv) {
		if (c >= 0x80u) {
			asciiOnly = false;
			break;
		}
	}
	if (asciiOnly) {
		std::string out(sv.size(), '\0');
		for (size_t i = 0; i < sv.size(); ++i) {
			char c = sv[i];
			out[i] = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : c;
		}
		return out;
	}
	return mapUtf8(sv, [](uint32_t cp) { return toUpper(cp); });
}

inline bool equalsIgnoreCaseUtf8(std::string_view a, std::string_view b) {
	size_t ia = 0;
	size_t ib = 0;
	while (ia < a.size() && ib < b.size()) {
		uint32_t ca = 0;
		uint32_t cb = 0;
		bool va = decodeUtf8Next(a, ia, ca);
		bool vb = decodeUtf8Next(b, ib, cb);
		if (va != vb) return false;
		if (va) {
			if (toLower(ca) != toLower(cb)) return false;
		} else {
			if (ca != cb) return false;
		}
	}
	return ia == a.size() && ib == b.size();
}

inline bool startsWithIgnoreCaseUtf8(std::string_view str, std::string_view prefix, size_t *matchByteLen = nullptr) {
	size_t is = 0;
	size_t ip = 0;
	while (ip < prefix.size()) {
		if (is >= str.size()) return false;
		uint32_t cs = 0;
		uint32_t cp = 0;
		bool vs = decodeUtf8Next(str, is, cs);
		bool vp = decodeUtf8Next(prefix, ip, cp);
		if (vs != vp) return false;
		if (vs) {
			if (toLower(cs) != toLower(cp)) return false;
		} else {
			if (cs != cp) return false;
		}
	}
	if (matchByteLen) {
		*matchByteLen = is;
	}
	return true;
}

inline bool endsWithIgnoreCaseUtf8(std::string_view str, std::string_view suffix) {
	if (suffix.empty()) return true;
	size_t i = 0;
	while (i < str.size()) {
		size_t matchedLen = 0;
		if (startsWithIgnoreCaseUtf8(str.substr(i), suffix, &matchedLen) && i + matchedLen == str.size()) {
			return true;
		}
		uint32_t dummy = 0;
		decodeUtf8Next(str, i, dummy);
	}
	return false;
}

inline int compareIgnoreCaseUtf8(std::string_view a, std::string_view b) {
	size_t ia = 0;
	size_t ib = 0;
	while (ia < a.size() && ib < b.size()) {
		uint32_t ca = 0;
		uint32_t cb = 0;
		bool va = decodeUtf8Next(a, ia, ca);
		bool vb = decodeUtf8Next(b, ib, cb);
		uint32_t la = va ? toLower(ca) : ca;
		uint32_t lb = vb ? toLower(cb) : cb;
		if (la != lb) return la < lb ? -1 : 1;
	}
	if (ia < a.size()) return 1;
	if (ib < b.size()) return -1;
	return 0;
}

inline std::string_view commonPrefixIgnoreCaseUtf8(std::string_view a, std::string_view b) {
	size_t ia = 0;
	size_t ib = 0;
	while (ia < a.size() && ib < b.size()) {
		size_t prevA = ia;
		uint32_t ca = 0;
		uint32_t cb = 0;
		bool va = decodeUtf8Next(a, ia, ca);
		bool vb = decodeUtf8Next(b, ib, cb);
		if (va != vb) {
			ia = prevA;
			break;
		}
		uint32_t la = va ? toLower(ca) : ca;
		uint32_t lb = vb ? toLower(cb) : cb;
		if (la != lb) {
			ia = prevA;
			break;
		}
	}
	return a.substr(0, ia);
}

inline std::string_view commonSuffixIgnoreCaseUtf8(std::string_view a, std::string_view b) {
	if (a.empty() || b.empty()) return {};
	size_t ia = 0;
	while (ia < a.size()) {
		std::string_view tailA = a.substr(ia);
		if (endsWithIgnoreCaseUtf8(b, tailA)) {
			return tailA;
		}
		uint32_t dummy = 0;
		decodeUtf8Next(a, ia, dummy);
	}
	return {};
}

inline size_t findIgnoreCaseUtf8(std::string_view full, std::string_view target, size_t pos = 0, size_t *matchByteLen = nullptr) {
	if (target.empty()) {
		if (matchByteLen) *matchByteLen = 0;
		return pos <= full.size() ? pos : std::string_view::npos;
	}
	if (pos >= full.size()) return std::string_view::npos;
	size_t i = pos;
	while (i < full.size()) {
		size_t startByte = i;
		size_t len = 0;
		if (startsWithIgnoreCaseUtf8(full.substr(startByte), target, &len)) {
			if (matchByteLen) *matchByteLen = len;
			return startByte;
		}
		uint32_t dummy = 0;
		decodeUtf8Next(full, i, dummy);
	}
	return std::string_view::npos;
}

inline size_t rfindIgnoreCaseUtf8(std::string_view full, std::string_view target, size_t pos = std::string_view::npos, size_t *matchByteLen = nullptr) {
	if (target.empty()) {
		if (matchByteLen) *matchByteLen = 0;
		return pos == std::string_view::npos ? full.size() : (pos < full.size() ? pos : full.size());
	}
	if (full.empty()) return std::string_view::npos;
	size_t limit = (pos == std::string_view::npos || pos >= full.size()) ? full.size() : (pos + 1);
	size_t lastMatch = std::string_view::npos;
	size_t lastLen = 0;
	size_t i = 0;
	while (i < limit) {
		size_t startByte = i;
		size_t len = 0;
		if (startsWithIgnoreCaseUtf8(full.substr(startByte), target, &len)) {
			lastMatch = startByte;
			lastLen = len;
		}
		uint32_t dummy = 0;
		decodeUtf8Next(full, i, dummy);
	}
	if (lastMatch != std::string_view::npos && matchByteLen) {
		*matchByteLen = lastLen;
	}
	return lastMatch;
}

} // namespace UnicodeCase
} // namespace Autolang

#endif
