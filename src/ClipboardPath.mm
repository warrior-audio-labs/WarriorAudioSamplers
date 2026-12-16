#import <Cocoa/Cocoa.h>
#include "ClipboardPath.hpp"
#include <cstdio>

static void logPasteDebug(const char* msg, const char* value = "") {
	FILE* f = std::fopen("/tmp/warrior-paste-debug.log", "a");
	if (!f) return;
	std::fprintf(f, "%s %s\n", msg, value ? value : "");
	std::fclose(f);
}

std::string getClipboardFilePath() {
	@autoreleasepool {
		NSPasteboard* pb = [NSPasteboard generalPasteboard];
		logPasteDebug("paste: start");

		// 1) Preferred: file URL objects (Finder copy)
		NSArray<Class>* classes = @[[NSURL class]];
		NSDictionary* options = @{NSPasteboardURLReadingFileURLsOnlyKey: @YES};
		NSArray<NSURL*>* urls = [pb readObjectsForClasses:classes options:options];
		logPasteDebug("paste: urls count", [[NSString stringWithFormat:@"%lu", (unsigned long)urls.count] UTF8String]);
		if (urls.count > 0) {
			NSURL* url = urls[0];
			if (url.isFileURL && url.path) {
				logPasteDebug("paste: found file url", [url.path UTF8String]);
				return std::string([url.path UTF8String]);
			}
		}

		// 2) Try NSURL from pasteboard (older compatibility path)
		NSURL* pbURL = [NSURL URLFromPasteboard:pb];
		if (pbURL && pbURL.isFileURL && pbURL.path) {
			logPasteDebug("paste: URLFromPasteboard", [pbURL.path UTF8String]);
			return std::string([pbURL.path UTF8String]);
		}

		// 3) Try public.file-url string
		NSString* fileURLString = [pb stringForType:@"public.file-url"];
		if (fileURLString.length > 0) {
			logPasteDebug("paste: public.file-url", [fileURLString UTF8String]);
			NSURL* url = [NSURL URLWithString:fileURLString];
			if (url && url.isFileURL && url.path) {
				return std::string([url.path UTF8String]);
			}
		}

		// 4) Try NSFilenamesPboardType / filenames
		NSArray* filenames = [pb propertyListForType:@"NSFilenamesPboardType"];
		if ([filenames isKindOfClass:[NSArray class]] && filenames.count > 0) {
			NSString* p = filenames[0];
			if ([p isKindOfClass:[NSString class]] && [[NSFileManager defaultManager] fileExistsAtPath:p]) {
				logPasteDebug("paste: NSFilenamesPboardType", [p UTF8String]);
				return std::string([p UTF8String]);
			}
		}

		// 5) Fallback: plain string that might be a path or file URL
		NSString* str = [pb stringForType:NSPasteboardTypeString];
		if (str.length > 0) {
			logPasteDebug("paste: string", [str UTF8String]);
			if ([str hasPrefix:@"file://"]) {
				NSURL* url = [NSURL URLWithString:str];
				if (url && url.isFileURL && url.path) return std::string([url.path UTF8String]);
			}
			NSString* expanded = [str stringByExpandingTildeInPath];
			if ([[NSFileManager defaultManager] fileExistsAtPath:expanded]) {
				return std::string([expanded UTF8String]);
			}
		}
		logPasteDebug("paste: no match");
		return std::string();
	}
}
