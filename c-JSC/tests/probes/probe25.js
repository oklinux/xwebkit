function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
miss("Promise",Promise,["resolve","reject","all","allSettled","race","any","withResolvers","try"]);
miss("Array",Array,["isArray","from","of","fromAsync"]);
miss("Object",Object,["keys","values","entries","assign","create","defineProperty","defineProperties","getOwnPropertyDescriptor","getOwnPropertyDescriptors","getOwnPropertyNames","getOwnPropertySymbols","getPrototypeOf","setPrototypeOf","is","freeze","seal","preventExtensions","isFrozen","isSealed","isExtensible","hasOwn","groupBy","fromEntries"]);
miss("String",String,["raw","fromCharCode","fromCodePoint","prototype"]);
miss("Number",Number,["isFinite","isInteger","isNaN","isSafeInteger","parseFloat","parseInt","MAX_VALUE","MIN_VALUE","EPSILON","MAX_SAFE_INTEGER","MIN_SAFE_INTEGER","POSITIVE_INFINITY","NEGATIVE_INFINITY","NaN"]);
miss("Symbol",Symbol,["for","keyFor","iterator","asyncIterator","hasInstance","isConcatSpreadable","match","matchAll","replace","search","species","split","toPrimitive","toStringTag","unscopables","dispose","asyncDispose","metadata"]);
miss("BigInt",BigInt,["asIntN","asUintN"]);
miss("RegExp",RegExp,["escape","prototype"]);
miss("Map",Map,["groupBy","prototype"]);
miss("ArrayBuffer",ArrayBuffer,["isView","prototype"]);
miss("SharedArrayBuffer",SharedArrayBuffer,["prototype"]);
miss("DataView",DataView,["prototype"]);
miss("TypedArray",Uint8Array,["from","of","BYTES_PER_ELEMENT","prototype"]);
miss("Intl.DateTimeFormat",Intl.DateTimeFormat.prototype,["format","formatToParts","formatRange","formatRangeToParts","resolvedOptions"]);
miss("Error",Error,["captureStackTrace","isError","prepareStackTrace","stackTraceLimit"]);
miss("Generator",Object.getPrototypeOf(function*(){}),["next","return","throw"]);
