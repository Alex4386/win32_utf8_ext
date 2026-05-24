/**
  * Win32 UTF-8 wrapper
  *
  * ----
  *
  * Initialization stubs.
  */

#ifndef WIN32_UTF8_NO_API
static BOOL w32u8_skip_module(HMODULE module);
static const w32u8_pair_t* w32u8_find_pair_by_name(const w32u8_dll_t *dll, const char *name);
static const w32u8_pair_t* w32u8_find_pair_by_address(const w32u8_dll_t *dll, ULONG_PTR address);
static const w32u8_dll_t* w32u8_find_wrapped_dll(const char *name);
static DWORD w32u8_patch_module_imports(HMODULE module);
#endif

#ifndef WIN32_UTF8_NO_API
const w32u8_dll_t* w32u8_get_wrapped_functions()
{
	// Yes, this is the prettiest way I came up with.
	extern const w32u8_pair_t comdlg32_pairs[];
	extern const w32u8_pair_t dsound_pairs[];
	extern const w32u8_pair_t gdi32_pairs[];
	extern const w32u8_pair_t kernel32_pairs[];
	extern const w32u8_pair_t msvcrt_pairs[];
	extern const w32u8_pair_t psapi_pairs[];
	extern const w32u8_pair_t shell32_pairs[];
	extern const w32u8_pair_t shlwapi_pairs[];
	extern const w32u8_pair_t user32_pairs[];
	extern const w32u8_pair_t version_pairs[];
	extern const w32u8_pair_t wininet_pairs[];

	static const w32u8_dll_t dlls[] = {
		{"comdlg32.dll", comdlg32_pairs},
		{"dsound.dll", dsound_pairs},
		{"gdi32.dll", gdi32_pairs},
		{"kernel32.dll", kernel32_pairs},
		{"msvcrt.dll", msvcrt_pairs},
		{"psapi.dll", psapi_pairs},
		{"shell32.dll", shell32_pairs},
		{"shlwapi.dll", shlwapi_pairs},
		{"user32.dll", user32_pairs},
		{"version.dll", version_pairs},
		{"wininet.dll", wininet_pairs},
		{ NULL }
	};
	return dlls;
}
#endif

UINT fallback_codepage = CP_ACP;

void w32u8_set_fallback_codepage(UINT codepage)
{
	fallback_codepage = codepage;
}

DWORD WINAPI w32u8_initialize(void *reserved)
{
	if(reserved) {
		w32u8_set_fallback_codepage(*(UINT*)reserved);
	}
#ifndef WIN32_UTF8_NO_API
	return w32u8_install_wrapped_functions();
#else
	return ERROR_SUCCESS;
#endif
}

void win32_utf8_init(void)
{
	version_init();
}

void win32_utf8_exit(void)
{
	kernel32_exit();
}

// Yes, this _has_ to be included in every project.
// Visual C++ won't use it when imported from a library
// and just defaults to msvcrt's one in this case.
BOOL APIENTRY DllMain(HMODULE hDll, DWORD ulReasonForCall, LPVOID lpReserved)
{
	(void)hDll;
	(void)lpReserved;

	switch(ulReasonForCall) {
		case DLL_PROCESS_ATTACH:
			win32_utf8_init();
			break;
		case DLL_PROCESS_DETACH:
			win32_utf8_exit();
			break;
	}
	return TRUE;
}

#ifndef WIN32_UTF8_NO_API
DWORD WINAPI w32u8_install_wrapped_functions(void)
{
	HANDLE snap;
	MODULEENTRY32W module;
	DWORD ret = ERROR_SUCCESS;

	snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
	if(snap == INVALID_HANDLE_VALUE) {
		return GetLastError();
	}

	ZeroMemory(&module, sizeof(module));
	module.dwSize = sizeof(module);
	if(Module32FirstW(snap, &module)) {
		do {
			DWORD cur = w32u8_patch_module_imports((HMODULE)module.modBaseAddr);
			if(cur != ERROR_SUCCESS && ret == ERROR_SUCCESS) {
				ret = cur;
			}
		} while(Module32NextW(snap, &module));
	} else {
		ret = GetLastError();
	}

	CloseHandle(snap);
	return ret;
}

static BOOL w32u8_skip_module(HMODULE module)
{
	wchar_t module_path[MAX_PATH];
	wchar_t windows_dir[MAX_PATH];
	size_t windows_len;
	HMODULE self = NULL;

	if(!module) {
		return TRUE;
	}
	if(GetModuleHandleExA(
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCSTR)&w32u8_install_wrapped_functions,
		&self
	) && module == self) {
		return TRUE;
	}
	if(GetModuleFileNameW(module, module_path, elementsof(module_path)) &&
		GetWindowsDirectoryW(windows_dir, elementsof(windows_dir))) {
		windows_len = wcslen(windows_dir);
		if(windows_len && windows_len < elementsof(windows_dir) - 1) {
			if(windows_dir[windows_len - 1] != L'\\') {
				windows_dir[windows_len++] = L'\\';
				windows_dir[windows_len] = L'\0';
			}
			if(_wcsnicmp(module_path, windows_dir, windows_len) == 0) {
				return TRUE;
			}
		}
	}
	return FALSE;
}

static const w32u8_pair_t* w32u8_find_pair_by_name(const w32u8_dll_t *dll, const char *name)
{
	const w32u8_pair_t *pair;

	if(!dll || !name) {
		return NULL;
	}
	for(pair = dll->funcs; pair && pair->ansi_name; pair++) {
		if(lstrcmpiA(pair->ansi_name, name) == 0) {
			return pair;
		}
	}
	return NULL;
}

static const w32u8_pair_t* w32u8_find_pair_by_address(const w32u8_dll_t *dll, ULONG_PTR address)
{
	HMODULE module;
	const w32u8_pair_t *pair;

	if(!dll || !address) {
		return NULL;
	}
	module = GetModuleHandleA(dll->name);
	if(!module) {
		return NULL;
	}
	for(pair = dll->funcs; pair && pair->ansi_name; pair++) {
		FARPROC original = GetProcAddress(module, pair->ansi_name);
		if((ULONG_PTR)original == address) {
			return pair;
		}
	}
	return NULL;
}

static const w32u8_dll_t* w32u8_find_wrapped_dll(const char *name)
{
	const w32u8_dll_t *dll;

	if(!name) {
		return NULL;
	}
	for(dll = w32u8_get_wrapped_functions(); dll && dll->name; dll++) {
		if(lstrcmpiA(dll->name, name) == 0) {
			return dll;
		}
	}
	return NULL;
}

static DWORD w32u8_patch_iat_slot(IMAGE_THUNK_DATA *thunk, const w32u8_pair_t *pair)
{
	DWORD old_protect;

	if(!pair || !pair->utf8_ptr || (ULONG_PTR)thunk->u1.Function == (ULONG_PTR)pair->utf8_ptr) {
		return ERROR_SUCCESS;
	}
	if(!VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), PAGE_READWRITE, &old_protect)) {
		return GetLastError();
	}
	thunk->u1.Function = (ULONG_PTR)pair->utf8_ptr;
	VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), old_protect, &old_protect);
	FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, sizeof(thunk->u1.Function));
	return ERROR_SUCCESS;
}

static DWORD w32u8_patch_module_imports(HMODULE module)
{
	BYTE *base;
	IMAGE_DOS_HEADER *dos;
	IMAGE_NT_HEADERS *nt;
	IMAGE_DATA_DIRECTORY import_dir;
	IMAGE_IMPORT_DESCRIPTOR *desc;
	DWORD ret = ERROR_SUCCESS;

	if(w32u8_skip_module(module)) {
		return ERROR_SUCCESS;
	}

	base = (BYTE*)module;
	dos = (IMAGE_DOS_HEADER*)base;
	if(dos->e_magic != IMAGE_DOS_SIGNATURE) {
		return ERROR_BAD_EXE_FORMAT;
	}

	nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
	if(nt->Signature != IMAGE_NT_SIGNATURE) {
		return ERROR_BAD_EXE_FORMAT;
	}

	import_dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if(!import_dir.VirtualAddress || !import_dir.Size) {
		return ERROR_SUCCESS;
	}

	desc = (IMAGE_IMPORT_DESCRIPTOR*)(base + import_dir.VirtualAddress);
	for(; desc->Name; desc++) {
		const char *dll_name = (const char*)(base + desc->Name);
		const w32u8_dll_t *wrapped_dll = w32u8_find_wrapped_dll(dll_name);
		IMAGE_THUNK_DATA *name_thunk;
		IMAGE_THUNK_DATA *addr_thunk;

		if(!wrapped_dll || !desc->FirstThunk) {
			continue;
		}

		addr_thunk = (IMAGE_THUNK_DATA*)(base + desc->FirstThunk);
		name_thunk = desc->OriginalFirstThunk
			? (IMAGE_THUNK_DATA*)(base + desc->OriginalFirstThunk)
			: NULL;

		for(; addr_thunk->u1.Function; addr_thunk++) {
			const w32u8_pair_t *pair = NULL;

			if(name_thunk && name_thunk->u1.AddressOfData) {
#ifdef _WIN64
				if(!(name_thunk->u1.Ordinal & IMAGE_ORDINAL_FLAG64))
#else
				if(!(name_thunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32))
#endif
				{
					IMAGE_IMPORT_BY_NAME *import_name =
						(IMAGE_IMPORT_BY_NAME*)(base + name_thunk->u1.AddressOfData);
					pair = w32u8_find_pair_by_name(wrapped_dll, (const char*)import_name->Name);
				}
				name_thunk++;
			} else {
				pair = w32u8_find_pair_by_address(wrapped_dll, (ULONG_PTR)addr_thunk->u1.Function);
			}

			if(pair) {
				DWORD cur = w32u8_patch_iat_slot(addr_thunk, pair);
				if(cur != ERROR_SUCCESS && ret == ERROR_SUCCESS) {
					ret = cur;
				}
			}
		}
	}
	return ret;
}
#endif
