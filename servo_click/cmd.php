<?
if(isset($_POST['s1']))
{
	file_put_contents('s1', $_POST['s1']);
	file_put_contents('s2', $_POST['s2']);
	file_put_contents('s3', $_POST['s3']);

}
if(isset($_POST['click']) && $_POST['click']==1)
{
	touch("click");
}
if(isset($_POST['sendfoto']))
{
	touch("sendfoto");
}

?>
<style type="text/css">
	input[type="range"] {
  width: 500px; /* общая длина ползунка */
  height: 20px;  /* толщина линии */
}
</style>

<table>
	<td>
<form method="post" id="ssf">
	
<input type="range" min="0" max="180" name="s1" id="ss1" value="<?=file_get_contents('s1')?>" onchange="document.getElementById('s1').innerHTML=this.value;this.form.submit();" style="transform: rotate(-180deg)"> <span id="s1"><?=file_get_contents('s1')?></span><br>
<input type="range" min="0" max="180" name="s2" id="ss2" value="<?=file_get_contents('s2')?>" onchange="document.getElementById('s2').innerHTML=this.value;this.form.submit();"><span id="s2"><?=file_get_contents('s2')?></span><br>
<input type="range" min="0" max="180" name="s3" value="<?=file_get_contents('s3')?>" onchange="document.getElementById('s3').innerHTML=this.value;this.form.submit();"><span id="s3"><?=file_get_contents('s3')?></span><br>
<input type="hidden" name="click" value="0" id="ss_click">
<input type="submit" name="">

</form>

<form method="post">

<input type="hidden" name="click" value="1">
<input type="submit" value="click">

</form>

<form method="post">

<input type="hidden" name="sendfoto" value="1">
<input type="submit" value="sendfoto">

</form>
<script type="text/javascript">
	
	function doclick(i1,i2)
	{
		document.getElementById('ss1').value=i1;
		document.getElementById('ss2').value=i2;
		document.getElementById('ss_click').value=1;
		document.getElementById('ssf').submit();
	}
</script>
<table>
	<tr>
		<td><button onclick="doclick(78,58)">1</button></td>
		<td><button onclick="doclick(70,61)">2</button></td>
		<td><button onclick="doclick(66,70)">3</button></td>
		<td><button onclick="doclick(68,93)">cancel</button></td>
	</tr>
	<tr>
		<td><button onclick="doclick(72,44)">4</button></td>
		<td><button onclick="doclick(61,44)">5</button></td>
		<td><button onclick="doclick(58,60)">6</button></td>
		<td><button onclick="doclick(55,73)">clear</button></td>
	</tr>
	<tr>
		<td><button onclick="doclick(64,31)">7</button></td>
		<td><button onclick="doclick(55,36)">8</button></td>
		<td><button onclick="doclick(49,43)">9</button></td>
		<td><button onclick="doclick(42,51)">enter</button></td>
	</tr>
	<tr>
		<!--td><button onclick="doclick(72,44)">func</button></td-->
		<td><button onclick="doclick(45,26)">0</button></td>
		<!--td><button onclick="doclick(58,60)">alfa</button></td-->

	</tr>
</table>

</td>
<!--td>
	foto<br>
	<script type="text/javascript">
		function r_img()
		{
			document.getElementById('img').src='img.php?id=EC:E3:34:18:A2:D0&zz='+Math.random();
			window.setTimeout(r_img,200);
		}
		window.setTimeout(r_img,200);
	</script>
	<img src="" id=img width=800>
</td-->
</table>