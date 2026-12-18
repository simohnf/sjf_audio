// Loads one AU bundle from a given path and prints its parameters as TSV.
#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>

static OSType fourcc(NSString* s) { const char* c = s.UTF8String; return ((OSType)c[0] << 24) | ((OSType)c[1] << 16) | ((OSType)c[2] << 8) | (OSType)c[3]; }

static NSString* text(AudioUnit au, AudioUnitParameterID pid, Float32 v)
{
    AudioUnitParameterStringFromValue s = { pid, &v, NULL };
    UInt32 size = sizeof(s);
    if (AudioUnitGetProperty(au, kAudioUnitProperty_ParameterStringFromValue, kAudioUnitScope_Global, 0, &s, &size) != noErr || !s.outString)
        return [NSString stringWithFormat:@"%g", v];
    return CFBridgingRelease(s.outString);
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        if (argc != 2) return 2;
        NSBundle* bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError* err = nil;
        if (![bundle loadAndReturnError:&err]) { fprintf(stderr, "load failed: %s\n", err.description.UTF8String); return 1; }
        NSDictionary* c = bundle.infoDictionary[@"AudioComponents"][0];
        AudioComponentDescription d = { fourcc(c[@"type"]), fourcc(c[@"subtype"]), fourcc(c[@"manufacturer"]), 0, 0 };
        CFBundleRef cf = CFBundleCreate(NULL, (__bridge CFURLRef)bundle.bundleURL);
        AudioComponentFactoryFunction factory = (AudioComponentFactoryFunction)CFBundleGetFunctionPointerForName(cf, (__bridge CFStringRef)c[@"factoryFunction"]);
        if (!factory) { fprintf(stderr, "no factory\n"); return 1; }
        AudioComponent comp = AudioComponentRegister(&d, (__bridge CFStringRef)c[@"name"], [c[@"version"] unsignedIntValue], factory);
        AudioUnit au = NULL;
        OSStatus st = AudioComponentInstanceNew(comp, &au);
        if (st != noErr) { fprintf(stderr, "instance failed %d\n", (int)st); return 1; }

        UInt32 size = 0;
        AudioUnitGetPropertyInfo(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, NULL);
        UInt32 n = size / sizeof(AudioUnitParameterID);
        AudioUnitParameterID* ids = malloc(size);
        AudioUnitGetProperty(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids, &size);

        printf("order\tid\tname\tgroup\tunit\tmin\tmax\tflags\tdefault\tat0\tat25\tat50\tat75\tat100\n");
        for (UInt32 i = 0; i < n; ++i) {
            AudioUnitParameterInfo info = {0};
            UInt32 is = sizeof(info);
            if (AudioUnitGetProperty(au, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, ids[i], &info, &is) != noErr) continue;
            NSString* name = info.cfNameString ? (__bridge NSString*)info.cfNameString : @(info.name);
            NSString* group = @"";
            if (info.flags & kAudioUnitParameterFlag_HasClump) {
                AudioUnitParameterNameInfo cn = { info.clumpID, -1, NULL };
                UInt32 cs = sizeof(cn);
                if (AudioUnitGetProperty(au, kAudioUnitProperty_ParameterClumpName, kAudioUnitScope_Global, 0, &cn, &cs) == noErr && cn.outName)
                    group = CFBridgingRelease(cn.outName);
            }
            printf("%u\t%u\t%s\t%s\t%u\t%g\t%g\t%u\t%s", i, ids[i], name.UTF8String, group.UTF8String, info.unit, info.minValue, info.maxValue, (unsigned)info.flags, text(au, ids[i], info.defaultValue).UTF8String);
            for (int q = 0; q <= 4; ++q)
                printf("\t%s", text(au, ids[i], info.minValue + (info.maxValue - info.minValue) * q / 4.0f).UTF8String);
            printf("\n");
        }
        fflush(stdout);
        _exit(0);
    }
}
