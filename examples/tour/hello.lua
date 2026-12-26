-- Greetings for every reader
local hello = {
    en = "Hello",
    ur = "خوش آمدید",
    es = "Hola",
    hi = "नमस्ते",
}

local function greet(lang)
    local word = hello[lang]
    return word .. ", Parse!"
end

for lang in pairs(hello) do
    print(greet(lang))
end
