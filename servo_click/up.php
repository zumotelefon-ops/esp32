servo3=1
delay=500
servo3=180
delay=500
<?
exit;
if(!isset($_GET['id']))
{
	exit('err');
}

$id=$_GET['id'];

if(isset($_FILES["imageFile"]))
{
	@mkdir('uploads/'. $id);
	$fn='uploads/'. $id.'/'. date('Y.m.d_H:i:s_') . basename($_FILES["imageFile"]["name"]);
	move_uploaded_file($_FILES["imageFile"]["tmp_name"], $fn);
	
	exit('upload ok');


}


$cmd="";




$cmd.="servo1=".file_get_contents('s1')."\n";
$cmd.="servo2=".file_get_contents('s2')."\n";
$cmd.="servo3=".file_get_contents('s3')."\n";
/*if(file_exists('click'))
{
	$cmd.="delay=500\n";
	$cmd.="servo3=55\n";	
	$cmd.="delay=500\n";
	$cmd.="servo3=180\n";	
	unlink('click');
}*/
//$cmd.="delay=3000\n";

/*if(file_exists('sendfoto'))
{
	$cmd.="sendfoto=1\n";	

	unlink('sendfoto');
}
else
{
	$cmd.="sendfoto=0\n";	
}*/


echo $cmd;


?>