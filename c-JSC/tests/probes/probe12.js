function check(label,obj,names){ if(!obj){console.log("NOOBJ "+label);return;} const miss=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)miss.push(n);} if(miss.length)console.log("MISS "+label+": "+miss.join(",")); }
check("Temporal",Temporal,["Now","Instant","ZonedDateTime","PlainDate","PlainTime","PlainDateTime","PlainYearMonth","PlainMonthDay","Duration","Calendar","TimeZone"]);
check("Temporal.Now",Temporal.Now,["instant","timeZoneId","plainDateISO","plainTimeISO","plainDateTimeISO","zonedDateTimeISO"]);
check("Temporal.Instant",Temporal.Instant,["from","fromEpochMilliseconds","fromEpochNanoseconds","compare"]);
check("Temporal.InstantProto",Temporal.Instant.prototype,["epochMilliseconds","epochNanoseconds","toISOString","toString","add","subtract","since","until","equals","round","toZonedDateTimeISO","toJSON","valueOf"]);
check("Iterator",Iterator,["from","concat","zip","map","filter","take","drop","flatMap","reduce","toArray","forEach","some","every","find"]);
check("IteratorProto",Iterator.prototype,["next","return","throw","map","filter","take","drop","flatMap","reduce","toArray","forEach","some","every","find"]);
check("DisposableStack",typeof DisposableStack==="function"?new DisposableStack():null,["disposed","use","adopt","defer","dispose","move","[Symbol.dispose]"]);
check("AsyncDisposableStack",typeof AsyncDisposableStack==="function"?new AsyncDisposableStack():null,["disposed","use","adopt","defer","disposeAsync","move"]);
check("WeakRef",typeof WeakRef==="function"?new WeakRef({}):null,["deref"]);
check("FinalizationRegistry",typeof FinalizationRegistry==="function"?new FinalizationRegistry(function(){}):null,["register","unregister"]);
check("Atomics",Atomics,["add","and","compareExchange","exchange","isLockFree","load","or","store","sub","wait","waitAsync","notify","xor"]);
check("Temporal.PlainDate",Temporal.PlainDate,["from","compare"]);
check("Temporal.Duration",Temporal.Duration,["from","compare"]);
