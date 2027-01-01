function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
miss("crypto",crypto,["getRandomValues","randomUUID","subtle"]);
miss("subtle",crypto.subtle,["digest","encrypt","decrypt","sign","verify","generateKey","deriveKey","deriveBits","importKey","exportKey","wrapKey","unwrapKey"]);
miss("Intl",Intl,["Collator","DateTimeFormat","NumberFormat","RelativeTimeFormat","PluralRules","ListFormat","Segmenter","DisplayNames","Locale","supportedValuesOf","getCanonicalLocales"]);
miss("WebAssembly",WebAssembly,["Module","Instance","Memory","Table","Global","Tag","Exception","compile","instantiate","validate","compileStreaming","instantiateStreaming"]);
miss("Atomics",Atomics,["add","and","compareExchange","exchange","isLockFree","load","or","store","sub","wait","waitAsync","notify","xor"]);
miss("Reflect",Reflect,["apply","construct","defineProperty","deleteProperty","get","getOwnPropertyDescriptor","getPrototypeOf","has","isExtensible","ownKeys","preventExtensions","set","setPrototypeOf"]);
miss("JSON",JSON,["parse","stringify","rawJSON","isRawJSON"]);
miss("Math",Math,["abs","acos","acosh","asin","asinh","atan","atanh","atan2","cbrt","ceil","clz32","cos","cosh","exp","expm1","floor","fround","hypot","imul","log","log1p","log10","log2","max","min","pow","random","round","sign","sin","sinh","sqrt","tan","tanh","trunc","sumPrecise"]);
