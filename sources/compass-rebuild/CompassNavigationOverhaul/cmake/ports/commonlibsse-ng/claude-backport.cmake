# Claude backport for Skyrim AE 1.7.104: Address Library format 5 + SKSE "AddressLibraryV5" plugin flag
# (+ PlayerCharacter 1.7.99 shift where used), applied to the CommonLib commit this mod was written against.
function(claude_replace file needle replacement)
    file(READ "${file}" _c)
    string(FIND "${_c}" "${needle}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "claude backport: anchor not found in ${file}: ${needle}")
    endif()
    string(REPLACE "${needle}" "${replacement}" _c "${_c}")
    file(WRITE "${file}" "${_c}")
endfunction()

set(CLAUDE_V5_ANCHOR "istream_t in(a_filename.data(), std::ios::in | std::ios::binary);")
set(CLAUDE_V5_BLOCK [=[{	// Claude backport: Address Library format 5 (Skyrim 1.7.x), dense uint32 offset table indexed by ID
				std::ifstream f5(a_filename.data(), std::ios::in | std::ios::binary);
				std::int32_t  fmt5 = 0;
				if (f5.is_open() && f5.read(reinterpret_cast<char*>(&fmt5), sizeof(fmt5)) && fmt5 == 5) {
					std::uint32_t ver5[4]{};
					char          name5[64]{};
					std::int32_t  tail5[3]{};
					f5.read(reinterpret_cast<char*>(ver5), sizeof(ver5));
					f5.read(name5, sizeof(name5));
					f5.read(reinterpret_cast<char*>(tail5), sizeof(tail5));
					const auto count5 = tail5[2];
					if (!f5 || count5 <= 0 ||
						!(Version(static_cast<std::uint16_t>(ver5[0]), static_cast<std::uint16_t>(ver5[1]), static_cast<std::uint16_t>(ver5[2]), static_cast<std::uint16_t>(ver5[3])) == a_version)) {
						return stl::report_and_error("address library v5: bad header or version mismatch"sv, a_failOnError);
					}
					auto map5 = L"CommonLibSSEOffsets-v5c-"s;
					map5 += a_version.wstring();
					const auto n5 = static_cast<std::size_t>(count5);
					const auto bytes5 = n5 * sizeof(mapping_t);
					if (_mmap.open(map5, bytes5)) {
						_id2offset = { static_cast<mapping_t*>(_mmap.data()), n5 };
					} else if (_mmap.create(map5, bytes5)) {
						_id2offset = { static_cast<mapping_t*>(_mmap.data()), n5 };
						std::vector<std::uint32_t> dense5(n5);
						f5.read(reinterpret_cast<char*>(dense5.data()), static_cast<std::streamsize>(n5 * sizeof(std::uint32_t)));
						if (!f5) {
							return stl::report_and_error("address library v5: file is truncated"sv, a_failOnError);
						}
						for (std::size_t i5 = 0; i5 < n5; ++i5) {
							_id2offset[i5] = { static_cast<std::uint64_t>(i5), static_cast<std::uint64_t>(dense5[i5]) };
						}
					} else {
						return stl::report_and_error("failed to create shared mapping (v5)"sv, a_failOnError);
					}
					return true;
				}
			}
			]=])
claude_replace("${SOURCE_PATH}/include/REL/Relocation.h" "${CLAUDE_V5_ANCHOR}" "${CLAUDE_V5_BLOCK}${CLAUDE_V5_ANCHOR}")
claude_replace("${SOURCE_PATH}/include/SKSE/Interfaces.h" "std::uint8_t        padding1 : 7 = 0;" "std::uint8_t        padding1 : 7 = 1;  // Claude backport: bit 1 of this dword = AddressLibraryV5")
claude_replace("${SOURCE_PATH}/include/RE/P/PlayerCharacter.h" "RelocateMemberIfNewer<PLAYER_RUNTIME_DATA>(SKSE::RUNTIME_SSE_1_6_629, this, 0x3D8, 0x3E0)" "RelocateMemberIfNewer<PLAYER_RUNTIME_DATA>(SKSE::RUNTIME_SSE_1_6_629, this, 0x3D8, (REL::Module::get().version().compare(REL::Version(1, 7, 99, 0)) == std::strong_ordering::less ? 0x3E0 : 0x3E8))")
# SKSEPlugin_Version is a PluginDeclaration; its struct-compatibility dword is SKSE's versionIndependenceEx.
claude_replace("${SOURCE_PATH}/include/SKSE/Interfaces.h" "Dependent = 0," "Dependent = 2,  // Claude backport: | kVersionIndependentEx_AddressLibraryV5")
claude_replace("${SOURCE_PATH}/include/SKSE/Interfaces.h" "Independent = 1\n" "Independent = 3\n")
# Runtime detection: this CommonLib only knew minor 6 as AE, so 1.7.x was classed SE (wrong IDs, wrong address
# library file name "version-1-7-104-0.bin"). Found by Grokbot 2026-12-05. Treat minor 7 as AE too.
claude_replace("${SOURCE_PATH}/include/REL/Relocation.h" "case 6:\n\t\t\t\t\t_instance._runtime = Runtime::AE;" "case 6:\n\t\t\t\t\tcase 7:\n\t\t\t\t\t_instance._runtime = Runtime::AE;")
claude_replace("${SOURCE_PATH}/include/REL/Relocation.h" "case 6:\n\t\t\t\t\t_runtime = Runtime::AE;" "case 6:\n\t\t\t\t\tcase 7:\n\t\t\t\t\t_runtime = Runtime::AE;")
