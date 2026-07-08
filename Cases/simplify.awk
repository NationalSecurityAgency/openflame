$0 ~ /^#line/ {
    number=$2
    if (NF > 2) file=$3
}
$0 !~ /^#line/ {
    if (number != "" && file == "") print "#line", number
    if (number != "" && file != "") print "#line", number, file
    number=""; file=""
    print
}
