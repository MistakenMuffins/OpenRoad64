-- Breaks a text into lines that are no wider than `width`, between words where it can. `look` is draw.textWidth's.
return function(text, width, look)
    local lines, line = {}, ""
    local function fits(longer)
        return draw.textWidth(longer, look) <= width
    end
    for word in text:gmatch("%S+") do
        local longer = line == "" and word or line .. " " .. word
        if fits(longer) then
            line = longer
        else
            if line ~= "" then
                table.insert(lines, line)
            end
            line = ""
            -- A word that is too long for any line is broken between two letters.
            for _, code in utf8.codes(word) do
                local letter = utf8.char(code)
                if line ~= "" and not fits(line .. letter) then
                    table.insert(lines, line)
                    line = ""
                end
                line = line .. letter
            end
        end
    end
    if line ~= "" or #lines == 0 then
        table.insert(lines, line)
    end
    return lines
end
