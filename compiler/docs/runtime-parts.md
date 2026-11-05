# Runtime recipe parts

In a native play build, `objects` lists each generated part below the row that owns its art. Its id is the owner's id followed by `/part/`, the art member, and the recipe's actual part path. `parent` is the owner id. `recipe` and `asset` name the existing `recipe:` and `part:` assets. `path`, `index`, `number`, `partParent`, `partParentPath`, and `tags` come from the recipe's rows for that row's stored identity. An unindexed part has index -1; an unknown part parent has number -1 and an empty path.

Listing and lookup read the current identity on every call. They ask the recipe for rows and do not call the part's art maker or retain art buffers. A child lookup returns its owner's kind and row, so the existing selection and outline operate on the whole drawn owner. Picking continues to name the owner.

`destroyed` is null: a wear line specifies how to apply a loss, but does not provide a generic inverse or a query for whether an arbitrary part is gone. A listed part is therefore a recipe part, not a claim that it is still visible. Games may use different wear types and semantics. The editor must not treat null as intact or destroyed.

Shipping builds do not include this view code or the extra identity columns.
