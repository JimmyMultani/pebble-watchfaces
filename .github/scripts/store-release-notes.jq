# Converts a release-please release body (markdown) into plain text for the
# Pebble App Store, which shows release notes verbatim.
#
# Usage: jq -r -f store-release-notes.jq   (input: the body as a JSON string)

# Keep only the first entry for each commit. release-please lists a squash
# commit twice when its message body repeats the title in Conventional Commits
# form. Lines without a commit link are always kept.
def dedupe_commits:
  reduce .[] as $line ({seen: {}, out: []};
    ([$line | scan("/commit/([0-9a-f]+)\\)") | .[0]] | first) as $sha
    | if $sha != null and .seen[$sha] then .
      else .out += [$line] | if $sha != null then .seen[$sha] = true else . end
      end)
  | .out;

gsub("\r"; "")
| split("\n")
# The store shows its own version and date header.
| map(select(test("^##? \\[?[0-9]+\\.") | not))
| dedupe_commits
| map(
    # Trailing " ([#1](url)) ([abc1234](url)), closes [#2](url)" references.
    gsub(" \\(\\[(#[0-9]+|[0-9a-f]{7,40})\\]\\([^)]*\\)\\)"; "")
    | sub(",? (refs|closes|fixes|resolves)( \\[[^\\]]*#[0-9]+\\]\\([^)]*\\))+$"; "")
    | gsub("\\[(?<text>[^\\]]+)\\]\\([^)]*\\)"; .text)
    | sub("^#+ (?<heading>.*)$"; .heading + ":")
    | sub("^[*-] "; "• ")
    | gsub("\\*\\*|`"; ""))
| join("\n")
| gsub("\n{2,}"; "\n\n")
| gsub(":\n\n•"; ":\n•")
| gsub("^\n+|\n+$"; "")
